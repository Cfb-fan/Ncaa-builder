// NCAA 14 recompiled runtime: audio -- the XAudio render driver and XMA decoder contexts.
// Personal project; not for redistribution.
//
// The game's audio engine registers a render-driver client that is called every 256 samples (48 kHz) to submit a
// 6-channel frame. On Windows those frames are mixed to stereo and played through the default output device.
// XMA (compressed sound: music, commentary, effects) is decoded by the WMA Pro decoder that Windows has, see XmaDecoder.
// Without it (Windows N, or not Windows) the contexts consume their input in real time and produce silence.
#include "host.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <string>
#include <memory>
#include <mutex>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#include <mfapi.h>
#include <mferror.h>
#include <mftransform.h>
#endif

using namespace host;
using Clock = std::chrono::steady_clock;

#define IMPL(name) LogImport(#name, ctx, true)

static constexpr uint32_t kFrameSamples = 256, kChannels = 6, kRate = 48000;

// ---------------------------------------------------------------- output device (Windows: waveOut)

#ifdef _WIN32
struct WaveOut
{
    HWAVEOUT dev = nullptr;
    static constexpr int kBuffers = 16;
    WAVEHDR hdr[kBuffers]{};
    std::vector<int16_t> data[kBuffers];
    int next = 0;

    bool Open()
    {
        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_PCM;
        f.nChannels = 2;
        f.nSamplesPerSec = kRate;
        f.wBitsPerSample = 16;
        f.nBlockAlign = 4;
        f.nAvgBytesPerSec = kRate * 4;
        if (waveOutOpen(&dev, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { dev = nullptr; return false; }
        for (int i = 0; i < kBuffers; i++) { data[i].resize(kFrameSamples * 2); hdr[i].dwFlags = WHDR_DONE; }
        return true;
    }

    void Submit(const int16_t* stereo)
    {
        if (!dev) return;
        WAVEHDR& h = hdr[next];
        // NCAA_AUDIODUMP also counts what the listener would hear as clicks
        static const bool count = getenv("NCAA_AUDIODUMP") != nullptr;
        static uint32_t frames = 0, dropped = 0, empty = 0;
        if (count)
        {
            if (!(h.dwFlags & WHDR_DONE)) dropped++;
            else if (frames > kBuffers && (hdr[(next + kBuffers - 1) % kBuffers].dwFlags & WHDR_DONE)) empty++;
            if (++frames % 1875 == 0) { fprintf(stderr, "[audio] last 10 s: %u frames dropped, %u times nothing left to play\n", dropped, empty); dropped = empty = 0; }
        }
        if (!(h.dwFlags & WHDR_DONE)) return; // device is behind: drop the frame rather than grow latency
        if (h.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(dev, &h, sizeof(h));
        static const bool quiet = getenv("NCAA_QUIET") != nullptr;      // for tests: no sound (and a window out of sight, see gpu.cpp)
        if (quiet) memset(data[next].data(), 0, kFrameSamples * 4);
        else memcpy(data[next].data(), stereo, kFrameSamples * 4);
        h = {};
        h.lpData = (LPSTR)data[next].data();
        h.dwBufferLength = kFrameSamples * 4;
        waveOutPrepareHeader(dev, &h, sizeof(h));
        waveOutWrite(dev, &h, sizeof(h));
        next = (next + 1) % kBuffers;
    }
};
static WaveOut g_out;
static std::once_flag g_outOnce;
#endif

// ---------------------------------------------------------------- render driver clients

// Online the game runs a second sound engine for voice chat, so there can be two clients. The console calls them one after the other
// and mixes them; the game counts on the first, because its callback (8303B420) fills one buffer (83ECE6E0) shared by all clients.
struct Client { uint32_t callback, arg, periodic; std::vector<float> waiting; }; // waiting: stereo sound for the mix
static std::mutex g_clientLock, g_callbackLock;
static std::map<uint32_t, Client> g_clients;
static uint32_t g_mainClient = 0;          // the one whose frames set the pace of the output
// One client at a time from the end of the callback's wait (threads.cpp) to the end of the callback (hooks.cpp). Not during the wait:
// an engine with nothing to say would hold up the other.
static thread_local bool t_inCallback = false;
void host::AudioCallbackLock(bool on)
{
    if (on == t_inCallback) return;
    t_inCallback = on;
    if (on) g_callbackLock.lock(); else g_callbackLock.unlock();
}
static uint32_t g_nextClient = 0;
static std::atomic<uint64_t> g_framesSubmitted{ 0 };

// XAudioRegisterRenderDriverClient(u32* callback { u32 function; u32 arg }, u32* driver)
HOST_IMPORT(XAudioRegisterRenderDriverClient)
{
    IMPL(XAudioRegisterRenderDriverClient);
    uint32_t cb = ctx.r3.u32;
    Client c{ Load32(cb), Load32(cb + 4), 0, {} };
    uint32_t id;
    {
        std::lock_guard lock(g_clientLock);
        id = 0x41550000 | (g_nextClient++ & 0xFFFF);
    }
#ifdef _WIN32
    std::call_once(g_outOnce, [] { if (!g_out.Open()) fprintf(stderr, "[audio] no output device\n"); });
#endif
    // one callback per 256-sample frame (5.33 ms)
    // the callback receives a pointer to a word holding its argument (the driver's "wrapped" argument)
    uint32_t wrapped = HeapAlloc(4);
    Store32(wrapped, c.arg);
    c.periodic = StartPeriodicGuestCall(c.callback, wrapped, 0, 1000000ull * kFrameSamples / kRate);
    {
        std::lock_guard lock(g_clientLock);
        g_clients[id] = c;
        if (!g_mainClient) g_mainClient = id;
    }
    fprintf(stderr, "[audio] render client %08X registered (callback %08X)\n", id, c.callback);
    if (ctx.r4.u32) Store32(ctx.r4.u32, id);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(XAudioUnregisterRenderDriverClient)
{
    IMPL(XAudioUnregisterRenderDriverClient);
    std::lock_guard lock(g_clientLock);
    auto it = g_clients.find(ctx.r3.u32);
    if (it != g_clients.end())
    {
        StopPeriodicGuestCall(it->second.periodic);
        g_clients.erase(it);
        if (g_mainClient == ctx.r3.u32) g_mainClient = g_clients.empty() ? 0 : g_clients.begin()->first;
    }
    ctx.r3.u64 = 0;
}

// XAudioSubmitRenderDriverFrame(driver, samples): 6 channels x 256 big-endian floats, channel-major
// (front left, front right, center, LFE, surround left, surround right)
HOST_IMPORT(XAudioSubmitRenderDriverFrame)
{
    IMPL(XAudioSubmitRenderDriverFrame);
    g_framesSubmitted++;
#ifdef _WIN32
    uint32_t s = ctx.r4.u32;
    auto sample = [s](uint32_t ch, uint32_t i) { uint32_t b = Load32(s + (ch * kFrameSamples + i) * 4); float f; memcpy(&f, &b, 4); return f; };
    float mix[kFrameSamples * 2];
    int16_t stereo[kFrameSamples * 2];
    for (uint32_t i = 0; i < kFrameSamples; i++)
    {
        float c = sample(2, i) * 0.707f;
        float l = sample(0, i) + c + sample(4, i) * 0.707f;
        float r = sample(1, i) + c + sample(5, i) * 0.707f;
        mix[i * 2] = l;
        mix[i * 2 + 1] = r;
    }
    std::lock_guard lock(g_clientLock);
    if (g_mainClient && ctx.r3.u32 != g_mainClient)
    {
        // another client: its sound waits for the main one's next frame (at most four frames, so it can't fall behind)
        auto it = g_clients.find(ctx.r3.u32);
        if (it != g_clients.end() && it->second.waiting.size() < std::size(mix) * 4) it->second.waiting.insert(it->second.waiting.end(), std::begin(mix), std::end(mix));
        ctx.r3.u64 = 0;
        return;
    }
    for (auto& [id, c] : g_clients)
        if (c.waiting.size() >= std::size(mix))
        {
            for (size_t i = 0; i < std::size(mix); i++) mix[i] += c.waiting[i];
            c.waiting.erase(c.waiting.begin(), c.waiting.begin() + std::size(mix));
        }
    for (size_t i = 0; i < std::size(mix); i++) stereo[i] = int16_t(std::clamp(mix[i], -1.0f, 1.0f) * 32767.0f);
    g_out.Submit(stereo);
    // NCAA_AUDIODUMP=file: the stereo sound as raw 16-bit 48 kHz samples; NCAA_XMADUMP=file: every XMA packet the game hands over
    static FILE* dump = getenv("NCAA_AUDIODUMP") ? fopen(getenv("NCAA_AUDIODUMP"), "wb") : nullptr;
    if (dump) { fwrite(stereo, 1, sizeof stereo, dump); if (g_framesSubmitted % 64 == 0) fflush(dump); }
#endif
    ctx.r3.u64 = 0;
}

// The Kinect echo-cancellation client isn't available
HOST_IMPORT(XAudioRegisterRenderDriverMECClient) { IMPL(XAudioRegisterRenderDriverMECClient); if (ctx.r4.u32) Store32(ctx.r4.u32, 0); ctx.r3.u64 = 0x80004005; }
HOST_IMPORT(XAudioUnregisterRenderDriverMECClient) { IMPL(XAudioUnregisterRenderDriverMECClient); ctx.r3.u64 = 0; }

HOST_IMPORT(XAudioGetRenderDriverTic) { IMPL(XAudioGetRenderDriverTic); ctx.r3.u64 = uint32_t(g_framesSubmitted.load()); }
HOST_IMPORT(XAudioCaptureRenderDriverFrame) { IMPL(XAudioCaptureRenderDriverFrame); ctx.r3.u64 = 0; }

// XAudioGetSpeakerConfig(u32* config): digital stereo-compatible 5.1
HOST_IMPORT(XAudioGetSpeakerConfig) { IMPL(XAudioGetSpeakerConfig); Store32(ctx.r3.u32, 0x00010001); ctx.r3.u64 = 0; }

// XAudioGetVoiceCategoryVolume(category, float* volume)
HOST_IMPORT(XAudioGetVoiceCategoryVolume)
{
    IMPL(XAudioGetVoiceCategoryVolume);
    float one = 1.0f; uint32_t bits; memcpy(&bits, &one, 4);
    if (ctx.r4.u32) Store32(ctx.r4.u32, bits);
    ctx.r3.u64 = 0;
}

// Ducking (lowering game audio under voice chat): disabled, all parameters zero
HOST_IMPORT(XAudioEnableDucker) { IMPL(XAudioEnableDucker); ctx.r3.u64 = 0; }
#define DUCKER_GET(name) HOST_IMPORT(name) { IMPL(name); if (ctx.r3.u32) Store32(ctx.r3.u32, 0); ctx.r3.u64 = 0; }
DUCKER_GET(XAudioGetDuckerLevel)
DUCKER_GET(XAudioGetDuckerThreshold)
DUCKER_GET(XAudioGetDuckerAttackTime)
DUCKER_GET(XAudioGetDuckerHoldTime)
DUCKER_GET(XAudioGetDuckerReleaseTime)

// ---------------------------------------------------------------- XMA contexts

#ifdef _WIN32
// XMA is WMA Pro with 512-sample frames and another packet header. An XMA packet is 2048 bytes: [6 bits frames that start here]
// [15 bits where the first of them starts][3][8 bits packets to skip], then the frames. A WMA Pro packet: [4 bits number][1 a frame
// starts here][1][15 bits as above], then the same frames. The decoder options are 0xD6 (ffmpeg calls XMA's 0x10D6; Windows refuses
// the 0x1000). Compared with ffmpeg's XMA decoder on the menu music: the same but for rounding (-105 dB).
class XmaDecoder
{
    struct Api
    {
        IClassFactory* factory = nullptr;
        decltype(&::MFCreateMediaType) CreateMediaType = nullptr;
        decltype(&::MFInitMediaTypeFromWaveFormatEx) InitMediaType = nullptr;
        decltype(&::MFCreateMemoryBuffer) CreateMemoryBuffer = nullptr;
        decltype(&::MFCreateSample) CreateSample = nullptr;
        bool ok = false;
        Api()
        {
            static const GUID decoder = { 0x2eeb4adf, 0x4578, 0x4d10, { 0xbc, 0xa7, 0xbb, 0x95, 0x5f, 0x56, 0x32, 0x0a } }; // CWMADecMediaObject
            static const GUID classFactory = { 0x00000001, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
            HMODULE mf = LoadLibraryA("mfplat.dll"), wma = LoadLibraryA("wmadmod.dll");
            if (mf && wma)
            {
                auto startup = (decltype(&::MFStartup))GetProcAddress(mf, "MFStartup");
                CreateMediaType = (decltype(CreateMediaType))GetProcAddress(mf, "MFCreateMediaType");
                InitMediaType = (decltype(InitMediaType))GetProcAddress(mf, "MFInitMediaTypeFromWaveFormatEx");
                CreateMemoryBuffer = (decltype(CreateMemoryBuffer))GetProcAddress(mf, "MFCreateMemoryBuffer");
                CreateSample = (decltype(CreateSample))GetProcAddress(mf, "MFCreateSample");
                auto get = (HRESULT(WINAPI*)(REFCLSID, REFIID, void**))GetProcAddress(wma, "DllGetClassObject");
                ok = startup && CreateMediaType && InitMediaType && CreateMemoryBuffer && CreateSample && get && SUCCEEDED(startup(MF_VERSION, MFSTARTUP_LITE))
                    && SUCCEEDED(get(decoder, classFactory, (void**)&factory));
            }
            fprintf(stderr, ok ? "[audio] XMA: decoded by Windows (wmadmod.dll)\n" : "[audio] XMA: Windows has no WMA Pro decoder; music and effects stay silent\n");
        }
    };
    static const Api& api() { static const Api a; return a; }

    IMFTransform* mft = nullptr;
    IMFSample* in = nullptr; IMFMediaBuffer* inBuffer = nullptr;
    IMFSample* out = nullptr; IMFMediaBuffer* outBuffer = nullptr;
    uint32_t channels = 0, number = 0;

    void Close()
    {
        for (IUnknown* u : { (IUnknown*)in, (IUnknown*)inBuffer, (IUnknown*)out, (IUnknown*)outBuffer, (IUnknown*)mft }) if (u) u->Release();
        mft = nullptr; in = out = nullptr; inBuffer = outBuffer = nullptr;
    }

    bool SetType(bool input, const WAVEFORMATEX* f, uint32_t size)
    {
        IMFMediaType* type = nullptr;
        if (FAILED(api().CreateMediaType(&type))) return false;
        HRESULT hr = api().InitMediaType(type, f, size);
        if (SUCCEEDED(hr)) hr = input ? mft->SetInputType(0, type, 0) : mft->SetOutputType(0, type, 0);
        type->Release();
        return SUCCEEDED(hr);
    }

    bool Open(uint32_t ch)
    {
        Close();
        channels = ch; number = 0;
        static const GUID transform = { 0xbf94c121, 0x5b05, 0x4e6f, { 0x80, 0x00, 0xba, 0x59, 0x89, 0x61, 0x41, 0x4d } };
        if (!api().ok || FAILED(api().factory->CreateInstance(nullptr, transform, (void**)&mft))) return false;
#pragma pack(push, 1)
        struct { WAVEFORMATEX w; uint16_t validBits; uint32_t speakers, reserved[2]; uint16_t options, reserved2; } wma{};
#pragma pack(pop)
        // (the frames are 512 samples at every rate the console has, and nothing here depends on the rate)
        wma.w = { 0x0162, WORD(ch), kRate, 24000, 2048, 16, 18 };
        wma.validBits = 16; wma.speakers = ch == 2 ? 3 : 4; wma.options = 0x00D6;
        WAVEFORMATEX pcm{ WAVE_FORMAT_PCM, WORD(ch), kRate, kRate * 2 * ch, WORD(2 * ch), 16, 0 };
        const bool ok = SetType(true, &wma.w, sizeof wma) && SetType(false, &pcm, sizeof pcm)
            && SUCCEEDED(api().CreateMemoryBuffer(2048, &inBuffer)) && SUCCEEDED(api().CreateSample(&in)) && SUCCEEDED(in->AddBuffer(inBuffer))
            && SUCCEEDED(api().CreateMemoryBuffer(1 << 17, &outBuffer)) && SUCCEEDED(api().CreateSample(&out)) && SUCCEEDED(out->AddBuffer(outBuffer));
        if (!ok) { fprintf(stderr, "[audio] XMA: no decoder for %u channels\n", ch); Close(); }
        return ok;
    }

public:
    XmaDecoder() = default;
    XmaDecoder(const XmaDecoder&) = delete;
    ~XmaDecoder() { Close(); }

    // a new stream begins
    void Reset() { if (mft && number) mft->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0); number = 0; }

    // One packet; its samples (interleaved) are added to pcm. False when there is no decoder.
    bool Decode(const uint8_t* packet, uint32_t ch, std::vector<int16_t>& pcm)
    {
        if ((!mft || ch != channels) && !Open(ch)) return false;
        const uint32_t header = uint32_t(packet[0]) << 24 | packet[1] << 16 | packet[2] << 8 | packet[3];
        const uint32_t frames = header >> 26, start = header >> 11 & 0x7FFF;
        BYTE* q = nullptr;
        if (FAILED(inBuffer->Lock(&q, nullptr, nullptr))) return false;
        uint64_t bits = uint64_t(number & 15) << 17 | uint64_t(frames ? 2 : 0) << 15 | start;
        int have = 21, w = 0;
        for (int i = 4; i < 2048; i++)
        {
            bits = bits << 8 | packet[i]; have += 8;
            while (have >= 8) { have -= 8; q[w++] = uint8_t(bits >> have); }
        }
        if (have) q[w++] = uint8_t(bits << (8 - have));
        memset(q + w, 0, 2048 - w);
        inBuffer->Unlock();
        inBuffer->SetCurrentLength(2048);
        in->SetSampleTime(number * 1000000ll);
        const size_t before = pcm.size();
        if (HRESULT hr = mft->ProcessInput(0, in, 0); FAILED(hr))
        {
            static int told = 0;
            if (told++ < 5) fprintf(stderr, "[audio] XMA: packet refused (%08lX, header %08X)\n", (unsigned long)hr, header);
        }
        else for (;;)
        {
            outBuffer->SetCurrentLength(0);
            MFT_OUTPUT_DATA_BUFFER o{ 0, out, 0, nullptr };
            DWORD status = 0, size = 0;
            BYTE* s = nullptr;
            hr = mft->ProcessOutput(0, 1, &o, &status);
            if (o.pEvents) o.pEvents->Release();
            if (FAILED(hr) || FAILED(outBuffer->Lock(&s, nullptr, &size))) break;
            pcm.insert(pcm.end(), (int16_t*)s, (int16_t*)(s + size / (2 * ch) * (2 * ch)));
            outBuffer->Unlock();
            if (!size) break;
        }
        // The decoder leaves out its delay at the start of a stream; the console's plays it. Keep the count the game expects.
        const size_t expected = size_t(frames) * 512 * ch, got = pcm.size() - before;
        if (number == 0 && got < expected) pcm.insert(pcm.begin() + before, expected - got, 0);
        number++;
        return true;
    }
};
#else
struct XmaDecoder { void Reset() {} bool Decode(const uint8_t*, uint32_t, std::vector<int16_t>&) { return false; } };
#endif

struct XmaContext
{
    std::shared_ptr<XmaDecoder> decoder = std::make_shared<XmaDecoder>();
    std::vector<int16_t> pcm;        // decoded samples not yet written to the output ring ...
    size_t pcmAt = 0;                // ... from here on
    bool enabled = false;
    uint32_t input[2] = {}, inputPackets[2] = {};
    bool inputValid[2] = {};
    int current = 0;                 // input buffer being decoded
    uint32_t packet = 0;             // next packet within it
    uint32_t inputReadOffset = 0;    // bits
    uint32_t output = 0, outputBlocks = 0, outputRead = 0, outputWrite = 0; // in 256-byte blocks
    bool outputValid = false;
    uint32_t channels = 1;
    Clock::time_point consumedUntil = Clock::now();
};

static std::mutex g_xmaLock;
static std::map<uint32_t, XmaContext> g_xma;

// Decodes packet by packet into the output ring for as long as that has room; the game makes room by moving its read offset.
// An input buffer is released once all its packets are written. Without a decoder the same happens with silence, in real time.
static void Advance(XmaContext& c)
{
    if (!c.enabled) return;
    const bool ring = c.output && c.outputBlocks > c.channels;
    for (;;)
    {
        // write what fits, a subframe (128 samples of every channel) at a time; the rest waits until the game reads output (like
        // the hardware, the decoder stalls while the output ring is full: dropping output made streams wait forever for it)
        while (ring && c.pcmAt < c.pcm.size())
        {
            const uint32_t room = (c.outputRead + c.outputBlocks - c.outputWrite - 1) % c.outputBlocks;
            if (!c.outputValid || room < c.channels) { c.outputValid = false; return; }
            for (uint32_t b = 0; b < c.channels; b++)
            {
                uint16_t* to = (uint16_t*)Ptr(c.output + c.outputWrite * 256);
                for (size_t i = 0; i < 128; i++, c.pcmAt++) to[i] = c.pcmAt < c.pcm.size() ? __builtin_bswap16(uint16_t(c.pcm[c.pcmAt])) : 0;
                c.outputWrite = (c.outputWrite + 1) % c.outputBlocks;
            }
        }
        c.pcm.clear(); c.pcmAt = 0;

        const auto now = Clock::now();
        if (!c.inputValid[c.current] || c.consumedUntil > now) return;
        if (c.packet >= std::max<uint32_t>(c.inputPackets[c.current], 1))
        {
            c.packet = 0;
            c.inputValid[c.current] = false;
            c.inputReadOffset = 32;
            c.current ^= 1;
            continue;
        }
        const uint8_t* packet = c.input[c.current] ? (const uint8_t*)Ptr(c.input[c.current] + c.packet * 2048) : nullptr;
        static FILE* dump = getenv("NCAA_XMADUMP") ? fopen(getenv("NCAA_XMADUMP"), "wb") : nullptr;
        if (dump && packet)
        {
            uint32_t info[4] = { c.output, c.channels, c.inputReadOffset, c.packet };
            fwrite(info, 1, sizeof info, dump); fwrite(packet, 1, 2048, dump); fflush(dump);
        }
        c.packet++;
        if (ring && packet && c.decoder->Decode(packet, c.channels, c.pcm)) continue;
        const uint32_t frames = std::max<uint32_t>(packet ? packet[0] >> 2 : 0, 1);
        if (ring) c.pcm.assign(size_t(frames) * 512 * c.channels, 0);
        c.consumedUntil = std::max(c.consumedUntil, now - std::chrono::milliseconds(50)) + std::chrono::microseconds(uint64_t(frames) * 512 * 1000000 / kRate);
    }
}

static XmaContext* Get(uint32_t addr)
{
    auto it = g_xma.find(addr);
    if (it == g_xma.end()) return nullptr;
    Advance(it->second);
    return &it->second;
}

static void XmaTrace(const char* name, PPCContext& ctx, const XmaContext* c)
{
    // NCAA_XMALOG=1: the first 400 calls per context (repeated write-offset polls collapsed), for debugging stalls
    static const bool on = getenv("NCAA_XMALOG") != nullptr;
    if (!on) return;
    static std::map<uint32_t, uint32_t> counts;
    static std::map<uint32_t, std::string> last;
    uint32_t& n = counts[ctx.r3.u32];
    if (n >= 400) return;
    if (last[ctx.r3.u32] == name && !strcmp(name, "XMAGetOutputBufferWriteOffset")) return;
    last[ctx.r3.u32] = name;
    n++;
    fprintf(stderr, "[xma %08X] %s r4=%08X r5=%08X | en=%d valid=%d/%d cur=%d pk=%u/%u out=%08X blocks=%u rd=%u wr=%u ovalid=%d ch=%u\n", ctx.r3.u32, name,
        ctx.r4.u32, ctx.r5.u32, c ? c->enabled : -1, c ? c->inputValid[0] : -1, c ? c->inputValid[1] : -1, c ? c->current : -1,
        c ? c->inputPackets[0] : 0, c ? c->inputPackets[1] : 0, c ? c->output : 0, c ? c->outputBlocks : 0, c ? c->outputRead : 0, c ? c->outputWrite : 0,
        c ? c->outputValid : -1, c ? c->channels : 0);
}
#define XMA_BEGIN(name) HOST_IMPORT(name) { IMPL(name); std::lock_guard lock(g_xmaLock); XmaContext* c = Get(ctx.r3.u32); XmaTrace(#name, ctx, c); if (!c) { ctx.r3.u64 = 0; return; }
#define XMA_END }

// XMACreateContext(u32* context)
HOST_IMPORT(XMACreateContext)
{
    IMPL(XMACreateContext);
    uint32_t addr = PhysicalAlloc(64, 256);
    {
        std::lock_guard lock(g_xmaLock);
        g_xma[addr] = XmaContext{};
    }
    Store32(ctx.r3.u32, addr);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(XMAReleaseContext)
{
    IMPL(XMAReleaseContext);
    std::lock_guard lock(g_xmaLock);
    g_xma.erase(ctx.r3.u32);
    ctx.r3.u64 = 0;
}

// XMA_CONTEXT_INIT: u32 input0, input0Packets, input1, input1Packets, inputReadOffset, output, outputBlocks,
//                   workBuffer, subframes, stereo (0 or 1), sampleRate (0 24, 1 32, 2 44.1, 3 48 kHz), loop...
XMA_BEGIN(XMAInitializeContext)
    uint32_t init = ctx.r4.u32;
    auto decoder = c->decoder;       // (kept: making one takes longer than starting it over)
    *c = XmaContext{};
    c->decoder = decoder;
    decoder->Reset();
    c->input[0] = Load32(init); c->inputPackets[0] = Load32(init + 4);
    c->input[1] = Load32(init + 8); c->inputPackets[1] = Load32(init + 12);
    c->inputReadOffset = Load32(init + 16);
    c->output = Load32(init + 20);
    if (c->output && c->output < 0x20000000) c->output |= 0xA0000000; // given as a physical address
    c->outputBlocks = Load32(init + 24);
    if (getenv("NCAA_XMALOG")) { fprintf(stderr, "[xma init]"); for (int i = 0; i < 14; i++) fprintf(stderr, " %08X", Load32(init + i * 4)); fprintf(stderr, "\n"); }
    c->channels = Load32(init + 36) ? 2 : 1;
    ctx.r3.u64 = 0;
XMA_END

XMA_BEGIN(XMAEnableContext) c->enabled = true; c->consumedUntil = Clock::now(); ctx.r3.u64 = 0; XMA_END
XMA_BEGIN(XMADisableContext) c->enabled = false; ctx.r3.u64 = 0; XMA_END

XMA_BEGIN(XMASetInputBuffer0) c->input[0] = ctx.r4.u32; c->inputPackets[0] = ctx.r5.u32; ctx.r3.u64 = 0; XMA_END
XMA_BEGIN(XMASetInputBuffer1) c->input[1] = ctx.r4.u32; c->inputPackets[1] = ctx.r5.u32; ctx.r3.u64 = 0; XMA_END
XMA_BEGIN(XMASetInputBuffer0Valid) c->inputValid[0] = true; ctx.r3.u64 = 0; XMA_END
XMA_BEGIN(XMASetInputBuffer1Valid) c->inputValid[1] = true; ctx.r3.u64 = 0; XMA_END
XMA_BEGIN(XMAIsInputBuffer0Valid) ctx.r3.u64 = c->inputValid[0]; XMA_END
XMA_BEGIN(XMAIsInputBuffer1Valid) ctx.r3.u64 = c->inputValid[1]; XMA_END
XMA_BEGIN(XMASetInputBufferReadOffset) c->inputReadOffset = ctx.r4.u32; ctx.r3.u64 = 0; XMA_END

XMA_BEGIN(XMASetOutputBufferValid) c->outputValid = true; ctx.r3.u64 = 0; XMA_END
XMA_BEGIN(XMAIsOutputBufferValid) ctx.r3.u64 = c->outputValid; XMA_END
XMA_BEGIN(XMASetOutputBufferReadOffset)
    c->outputRead = c->outputBlocks ? ctx.r4.u32 % c->outputBlocks : 0;
    c->outputValid = true;
    ctx.r3.u64 = 0;
XMA_END
XMA_BEGIN(XMAGetOutputBufferWriteOffset) ctx.r3.u64 = c->outputWrite; XMA_END
