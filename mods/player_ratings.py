"""Player ratings: what they are called, and how the game's overall rating comes out of them.

The overall of every player in the game is a weighted sum of his ratings, by position, rounded. The weights were worked out from the
players themselves (a least-squares fit; the rest is the rounding).
"""
GROUPS = [
    ('Athlete', [('PSPD', 'Speed'), ('PACC', 'Acceleration'), ('PAGI', 'Agility'), ('PSTR', 'Strength'), ('PJMP', 'Jumping'), ('PSTA', 'Stamina'), ('PINJ', 'Toughness')]),
    ('Mind', [('PAWR', 'Awareness'), ('PPRC', 'Play recognition'), ('PPOE', 'Potential')]),
    ('Passing', [('PTHP', 'Throw power'), ('PTHA', 'Throw accuracy')]),
    ('Running', [('PCAR', 'Carrying'), ('PBCV', 'Vision'), ('PBTK', 'Break tackle'), ('PTRK', 'Trucking'), ('PESV', 'Elusiveness'), ('PSAR', 'Stiff arm'), ('PSMV', 'Spin move'), ('PJMV', 'Juke move')]),
    ('Receiving', [('PCTH', 'Catching'), ('SPCT', 'Spectacular catch'), ('TRAF', 'Catch in traffic'), ('PRTR', 'Route running'), ('RELS', 'Release')]),
    ('Blocking', [('PPBK', 'Pass block'), ('PPBS', 'Pass block strength'), ('PPBF', 'Pass block footwork'), ('PRBK', 'Run block'), ('PRBS', 'Run block strength'), ('PBFW', 'Run block footwork'), ('PIBL', 'Impact block')]),
    ('Defense', [('PTAK', 'Tackle'), ('PHIT', 'Hit power'), ('PBSH', 'Block shedding'), ('PPMV', 'Power moves'), ('PFMV', 'Finesse moves'), ('PPRS', 'Pursuit'), ('PMCV', 'Man coverage'), ('PZCV', 'Zone coverage'), ('PYRS', 'Press')]),
    ('Kicking', [('PKPR', 'Kick power'), ('PKAC', 'Kick accuracy'), ('PKRT', 'Returns')]),
]
RATINGS = [f for _, l in GROUPS for f, _ in l]
POSITIONS = 'QB HB FB WR TE LT LG C RG RT LE RE DT LOLB MLB ROLB CB FS SS K P'.split()       # as PLAY.PPOS counts them
# position -> rating -> weight; '' is what is added at the end
FORMULA = {
    'QB': {'PAGI': 0.0373, 'PSPD': 0.1518, 'PACC': 0.027, 'PAWR': 0.3597, 'PTHP': 0.547, 'PTHA': 0.5893, 'PINJ': 0.0254, 'PBTK': 0.0429, '': -61.624},
    'HB': {'PSTR': 0.0421, 'PAGI': 0.101, 'PSPD': 0.3884, 'PACC': 0.1873, 'PAWR': 0.1063, 'PCTH': 0.0925, 'PCAR': 0.1882, 'PTRK': 0.0255, 'PESV': 0.0286, 'PBCV': 0.1019, 'PSAR': 0.0142, 'PSMV': 0.0319, 'PINJ': 0.0461, 'PBTK': 0.3881, '': -59.906},
    'FB': {'PSTR': 0.0527, 'PAGI': 0.0362, 'PSPD': 0.1589, 'PACC': 0.0475, 'PAWR': 0.0965, 'PCTH': 0.0697, 'PCAR': 0.1489, 'PTRK': 0.0266, 'PBTK': 0.1975, 'PPBK': 0.1783, 'PRBK': 0.6607, 'PIBL': 0.0613, 'PINJ': 0.026, 'PBCV': 0.0569, 'PESV': 0.0584, '': -61.304},
    'WR': {'PSTR': 0.0209, 'PAGI': 0.148, 'PSPD': 0.3655, 'PACC': 0.2181, 'PAWR': 0.0812, 'PCTH': 0.3807, 'PRBK': 0.0285, 'PJMP': 0.0349, 'PBCV': 0.0199, 'PSAR': 0.0192, 'PSMV': 0.02, 'PJMV': 0.0205, 'PINJ': 0.0222, 'SPCT': 0.0768, 'PRTR': 0.1674, 'RELS': 0.0724, 'PBTK': 0.0764, '': -62.653},
    'TE': {'PSTR': 0.0467, 'PAGI': 0.0777, 'PSPD': 0.1805, 'PACC': 0.0605, 'PAWR': 0.0989, 'PCTH': 0.2071, 'PPBK': 0.2942, 'PRBK': 0.4188, 'PJMP': 0.0242, 'PTRK': 0.0214, 'PESV': 0.025, 'PBCV': 0.0193, 'PSAR': 0.0192, 'PJMV': 0.0303, 'PIBL': 0.069, 'PINJ': 0.0449, 'SPCT': 0.0725, 'PRTR': 0.1393, 'RELS': 0.0153, 'PBTK': 0.0889, '': -67.44},
    'LT': {'PSTR': 0.1595, 'PAGI': 0.049, 'PSPD': 0.0514, 'PACC': 0.0652, 'PAWR': 0.0903, 'PPBK': 0.5694, 'PRBK': 0.5752, 'PIBL': 0.088, 'PINJ': 0.0418, '': -58.208},
    'LG': {'PSTR': 0.1695, 'PAGI': 0.0524, 'PSPD': 0.0515, 'PACC': 0.0625, 'PAWR': 0.0981, 'PPBK': 0.51, 'PRBK': 0.5833, 'PIBL': 0.1094, 'PINJ': 0.051, 'PSTA': -0.0169, '': -56.862},
    'C': {'PSTR': 0.1746, 'PAGI': 0.0593, 'PSPD': 0.0561, 'PACC': 0.0665, 'PAWR': 0.0944, 'PPBK': 0.5479, 'PRBK': 0.6071, 'PIBL': 0.1048, 'PINJ': 0.0489, '': -61.084},
    'RG': {'PSTR': 0.1675, 'PAGI': 0.0599, 'PSPD': 0.0523, 'PACC': 0.0504, 'PAWR': 0.0965, 'PPBK': 0.5198, 'PRBK': 0.5891, 'PIBL': 0.1021, 'PINJ': 0.0413, '': -57.474},
    'RT': {'PSTR': 0.1502, 'PAGI': 0.0502, 'PSPD': 0.048, 'PACC': 0.0608, 'PAWR': 0.0892, 'PPBK': 0.5721, 'PRBK': 0.5595, 'PIBL': 0.1055, 'PINJ': 0.0466, '': -57.594},
    'LE': {'PSTR': 0.218, 'PAGI': 0.1132, 'PSPD': 0.1578, 'PACC': 0.1479, 'PAWR': 0.1133, 'PTAK': 0.3091, 'PPMV': 0.1011, 'PFMV': 0.0983, 'PBSH': 0.2139, 'PPRS': 0.1019, 'PPRC': 0.106, 'PZCV': 0.0546, 'PINJ': 0.0483, 'PHIT': 0.1011, '': -65.175},
    'RE': {'PSTR': 0.2132, 'PAGI': 0.1077, 'PSPD': 0.1613, 'PACC': 0.141, 'PAWR': 0.117, 'PTAK': 0.3138, 'PPMV': 0.1004, 'PFMV': 0.1107, 'PBSH': 0.2103, 'PPRS': 0.1032, 'PPRC': 0.0985, 'PMCV': 0.0125, 'PZCV': 0.0415, 'PINJ': 0.0475, 'PHIT': 0.1093, '': -65.288},
    'DT': {'PSTR': 0.3057, 'PAGI': 0.1016, 'PSPD': 0.1002, 'PACC': 0.1003, 'PAWR': 0.1091, 'PTAK': 0.3019, 'PPMV': 0.0991, 'PFMV': 0.1063, 'PBSH': 0.3123, 'PPRS': 0.103, 'PPRC': 0.0982, 'PINJ': 0.0516, 'PHIT': 0.0991, '': -65.523},
    'LOLB': {'PSTR': 0.1742, 'PAGI': 0.0513, 'PSPD': 0.2184, 'PACC': 0.083, 'PAWR': 0.0877, 'PCTH': 0.0498, 'PTAK': 0.3588, 'PPMV': 0.0519, 'PFMV': 0.0419, 'PBSH': 0.1775, 'PPRS': 0.0857, 'PPRC': 0.1755, 'PMCV': 0.0742, 'PZCV': 0.0905, 'PINJ': 0.0375, 'PHIT': 0.0775, '': -62.912},
    'MLB': {'PSTR': 0.1723, 'PAGI': 0.0498, 'PSPD': 0.1646, 'PACC': 0.0665, 'PAWR': 0.0892, 'PCTH': 0.0437, 'PTAK': 0.405, 'PPMV': 0.0422, 'PFMV': 0.0347, 'PBSH': 0.175, 'PPRS': 0.0751, 'PPRC': 0.2391, 'PMCV': 0.0686, 'PZCV': 0.0866, 'PINJ': 0.0343, 'PHIT': 0.0831, '': -62.411},
    'ROLB': {'PSTR': 0.1715, 'PAGI': 0.0471, 'PSPD': 0.2158, 'PACC': 0.0807, 'PAWR': 0.0932, 'PCTH': 0.0473, 'PTAK': 0.3495, 'PPMV': 0.0492, 'PFMV': 0.0392, 'PBSH': 0.1749, 'PPRS': 0.0907, 'PPRC': 0.1765, 'PMCV': 0.0843, 'PZCV': 0.0834, 'PINJ': 0.0361, 'PHIT': 0.0879, '': -62.217},
    'CB': {'PSTR': 0.0426, 'PAGI': 0.0963, 'PSPD': 0.4118, 'PACC': 0.1598, 'PAWR': 0.0868, 'PCTH': 0.0381, 'PTAK': 0.0778, 'PJMP': 0.0361, 'PPRS': 0.0789, 'PPRC': 0.0864, 'PMCV': 0.288, 'PZCV': 0.2797, 'PINJ': 0.0349, 'PYRS': 0.0796, '': -71.84},
    'FS': {'PSTR': 0.055, 'PAGI': 0.0813, 'PSPD': 0.2683, 'PACC': 0.0946, 'PAWR': 0.0844, 'PCTH': 0.0442, 'PTAK': 0.2615, 'PJMP': 0.0389, 'PBSH': 0.0134, 'PPRS': 0.0882, 'PPRC': 0.125, 'PMCV': 0.2103, 'PZCV': 0.2639, 'PINJ': 0.0329, 'PHIT': 0.0362, 'PYRS': 0.0434, '': -57.743},
    'SS': {'PSTR': 0.0447, 'PAGI': 0.0838, 'PSPD': 0.2519, 'PACC': 0.0735, 'PAWR': 0.0849, 'PCTH': 0.0388, 'PTAK': 0.3209, 'PJMP': 0.0364, 'PBSH': 0.0418, 'PPRS': 0.0749, 'PPRC': 0.1216, 'PMCV': 0.1493, 'PZCV': 0.2525, 'PINJ': 0.0386, 'PHIT': 0.0745, 'PYRS': 0.0414, '': -56.795},
    'K': {'PAWR': 0.0452, 'PKPR': 0.4544, 'PKAC': 0.4981, 'PRBK': 0.0156, 'PIBL': -0.0159, '': 0.231},
    'P': {'PAWR': 0.0435, 'PKPR': 0.4905, 'PKAC': 0.4648, '': 0.119},
}


def overall(pos, r):
    """pos: 'QB'...; r: rating -> value"""
    w = FORMULA[pos]
    return max(40, min(99, round(w[''] + sum(v * r[f] for f, v in w.items() if f))))
