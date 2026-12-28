# Third-party work

Nothing below is copied into this repository unless it says so; the builder downloads the rest from its makers.

## XenonRecomp

https://github.com/hedge-dev/XenonRecomp. `recomp/xenonrecomp-ncaa14.patch` changes it and contains lines of it.

> # MIT License
>
> Copyright (c) 2025 hedge-dev and contributors
>
> Permission is hereby granted, free of charge, to any person obtaining a copy
> of this software and associated documentation files (the "Software"), to deal
> in the Software without restriction, including without limitation the rights
> to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
> copies of the Software, and to permit persons to whom the Software is
> furnished to do so, subject to the following conditions:
>
> - The above copyright notice and this permission notice shall be included in all
> copies or substantial portions of the Software.
>
> - THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
> IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
> FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
> AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
> LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
> OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
> SOFTWARE.

The part of the patch for `thirdparty/disasm/ppc-dis.c` changes a file of the GNU binutils, Copyright 1994-2007 Free Software Foundation, Inc.,
which is under the GNU General Public License, version 2 or later (https://www.gnu.org/licenses/).

## Xenia

https://github.com/xenia-project/xenia. `runtime_latest/ordinals.cpp` was made from its export tables, and some texture address
calculations in `runtime_latest/xenos.cpp` and `render.cpp` follow it.

> Copyright (c) 2015, Ben Vanik.
> All rights reserved.
>
> Redistribution and use in source and binary forms, with or without
> modification, are permitted provided that the following conditions are met:
>     * Redistributions of source code must retain the above copyright
>       notice, this list of conditions and the following disclaimer.
>     * Redistributions in binary form must reproduce the above copyright
>       notice, this list of conditions and the following disclaimer in the
>       documentation and/or other materials provided with the distribution.
>     * Neither the name of the project nor the
>       names of its contributors may be used to endorse or promote products
>       derived from this software without specific prior written permission.
>
> THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
> ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
> WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
> DISCLAIMED. IN NO EVENT SHALL BEN VANIK BE LIABLE FOR ANY
> DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
> (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
> LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
> ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
> (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
> SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## Downloaded while building

fmt (MIT), libmspack (LGPL 2.1), SIMDe (MIT), tiny-AES-c (public domain), toml++ (MIT), xxHash (BSD 2-Clause), Python (PSF License),
llvm-mingw (Apache 2.0 with LLVM exceptions, and others), CMake (BSD 3-Clause), Ninja (Apache 2.0),
ffmpeg (GPL 3) in imageio-ffmpeg (BSD 2-Clause).

## Other people's art, fetched from their own pages

Not in this repository or its releases. When a person adds College Football Revamped, their builder reads these from where their makers
published them, for that person's own game:

- FCS uniforms and logos: https://github.com/ericfox5/fcs-mod-companion (`mods/fcs_uniforms.json` lists where in its release files they are)
- the bracket's pictures and three logos: NCAA 14 Dynasty Tool, https://github.com/Bowersrd/NCAA14DynastyToolRelease

If you made one of these, or something in the intro video, and don't want it used here, open an issue and it will be taken out.
