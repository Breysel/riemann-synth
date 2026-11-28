// The presets, as the web version has them. Written by scripts/presets.mjs from web/riemann-synth.js: change them there.
#pragma once

#include "patch.h"

#include <vector>

namespace riemann
{

inline const std::vector<Preset> &presets()
{
    static const std::vector<Preset> all{
        {"primecho", "primes", "Primes as an echo", {{1009.0, 1.0, 1.51, 1.0, 7100.0, 0.002, 0.157, 0.083, 16, false, false}, 0.11, 0.5835765856339492, 1.0, 2, {GrooveKind::held, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"pcascade", "primes", "Prime cascade", {{965.0, 1.0, 1.51, 0.53, 7100.0, 0.002, 0.701, 0.601, 32, true, true}, 0.13, 0.3357921019231932, 0.31, 2, {GrooveKind::arp, ArpOrder::diverge, ArpRhythm::straight, 3, 2, 1}}},
        {"parptop", "primes", "Prime ladder", {{1999.0, 1.0, 1.51, 0.0, 13000.0, 0.002, 1.1, 0.701, 32, true, false}, 0.23, 0.5835765856339492, 0.07, 2, {GrooveKind::arp, ArpOrder::updown, ArpRhythm::straight, 6, 1, 2}}},
        {"prain", "primes", "Prime rain", {{2999.0, 1.0, 1.51, 0.0, 16000.0, 0.002, 0.503, 0.601, 32, true, false}, 0.31, 0.7132104434506291, 0.07, 2, {GrooveKind::arp, ArpOrder::random, ArpRhythm::straight, 3, 2, 2}}},
        {"plucklr", "primes", "Prime pluck", {{1009.0, 1.0, 1.31, 1.0, 7100.0, 0.002, 0.157, 0.083, 16, true, false}, 0.13, 0.3357921019231932, 0.23, 2, {GrooveKind::stabs, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"primearp", "primes", "Prime arp", {{1999.0, 1.0, 1.51, 0.53, 7300.0, 0.002, 0.307, 0.199, 32, false, false}, 0.19, 0.5835765856339492, 0.29, 2, {GrooveKind::arp, ArpOrder::up, ArpRhythm::primes, 3, 2, 0}}},
        {"ppad", "primes", "Prime pad", {{1930.0, 1.0, 1.51, 0.13, 1300.0, 0.199, 0.0, 1.3, 32, true, true}, 0.29, 0.7132104434506291, 0.0, 2, {GrooveKind::held, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"ptop", "primes", "Prime chime", {{3860.0, 1.0, 1.51, 0.0, 16000.0, 0.002, 0.0, 1.1, 64, true, false}, 0.0, 0.5835765856339492, 0.0, 2, {GrooveKind::one, ArpOrder::up, ArpRhythm::straight, 3, 2, 2}}},
        {"primes", "primes", "Listen to the primes", {{1999.0, 1.0, 1.51, 0.0, 11300.0, 0.002, 0.0, 1.1, 64, true, false}, 0.0, 0.5835765856339492, 0.07, 2, {GrooveKind::one, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"glass", "bells", "Glass bell", {{2999.0, 1.0, 0.79, 0.47, 13000.0, 0.002, 2.3, 1.7, 32, false, false}, 0.31, 0.5835765856339492, 0.13, 2, {GrooveKind::arp, ArpOrder::up, ArpRhythm::straight, 9, 2, 0}}},
        {"sinebell", "bells", "Sine bell, high", {{2999.0, 1.0, 0.79, 0.0, 16000.0, 0.002, 2.3, 1.7, 32, false, false}, 0.31, 0.5835765856339492, 0.13, 2, {GrooveKind::arp, ArpOrder::up, ArpRhythm::straight, 9, 2, 0}}},
        {"musicbox", "bells", "Music box", {{1499.0, 1.0, 1.51, 0.13, 16000.0, 0.002, 0.701, 0.307, 32, false, false}, 0.31, 0.5835765856339492, 0.23, 2, {GrooveKind::arp, ArpOrder::updown, ArpRhythm::straight, 3, 2, 0}}},
        {"pluck", "plucks", "Pluck", {{1009.0, 1.0, 1.51, 1.0, 7100.0, 0.002, 0.157, 0.083, 16, false, false}, 0.13, 0.3357921019231932, 0.23, 2, {GrooveKind::stabs, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"house", "plucks", "House stab", {{1201.0, 0.97, 1.51, 1.0, 4700.0, 0.002, 0.239, 0.199, 16, false, false}, 0.29, 0.4522976709946303, 0.31, 2, {GrooveKind::stabs, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"trackstabs", "plucks", "Track stabs", {{1009.0, 1.0, 1.97, 1.0, 7100.0, 0.002, 0.157, 0.083, 16, false, false}, 0.17, 0.4522976709946303, 0.29, 2, {GrooveKind::stabs, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"pulse", "plucks", "Pulse", {{2003.0, 1.0, 1.51, 0.71, 6100.0, 0.002, 0.101, 0.101, 16, false, false}, 0.17, 0.3357921019231932, 0.41, 1, {GrooveKind::pulse, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"keller", "plucks", "Keller pulse", {{1009.0, 0.89, 1.51, 1.0, 1300.0, 0.002, 0.149, 0.113, 16, false, false}, 0.13, 0.5835765856339492, 0.23, 2, {GrooveKind::pulse, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"stabs", "plucks", "Stabs, scattered", {{1009.0, 0.0, 1.51, 1.0, 7100.0, 0.002, 0.157, 0.083, 16, false, false}, 0.13, 0.3357921019231932, 0.19, 2, {GrooveKind::stabs, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"pad", "pads", "Supersaw pad", {{1009.0, 0.0, 1.51, 1.0, 3700.0, 0.029, 0.0, 0.251, 16, false, false}, 0.17, 0.5835765856339492, 0.11, 2, {GrooveKind::held, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"trackpad", "pads", "Track pad", {{1009.0, 0.0, 1.51, 1.0, 1300.0, 0.199, 0.0, 0.307, 16, false, false}, 0.11, 0.5835765856339492, 0.07, 2, {GrooveKind::held, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"hit", "pads", "Track hit", {{1009.0, 1.0, 1.79, 1.0, 5300.0, 0.003, 0.701, 1.1, 16, false, false}, 0.23, 0.5835765856339492, 0.17, 2, {GrooveKind::held, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"wide", "pads", "Wide pad", {{1201.0, 0.0, 1.97, 1.0, 4300.0, 0.307, 0.0, 1.3, 32, false, false}, 0.41, 0.8553172051959429, 0.11, 2, {GrooveKind::held, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"sinepad", "pads", "Sine pad", {{1301.0, 0.0, 1.13, 0.0, 6100.0, 0.503, 0.0, 1.7, 32, false, false}, 0.37, 0.7132104434506291, 0.13, 2, {GrooveKind::held, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"dark", "pads", "Dark pad", {{1601.0, 0.0, 1.31, 1.0, 1100.0, 0.701, 0.0, 2.3, 32, false, false}, 0.43, 0.9461246192171454, 0.11, 2, {GrooveKind::held, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"trance", "arps", "Trance arp", {{1103.0, 1.0, 1.51, 1.0, 5300.0, 0.002, 0.229, 0.199, 32, false, false}, 0.23, 0.4522976709946303, 0.37, 2, {GrooveKind::arp, ArpOrder::up, ArpRhythm::straight, 3, 2, 0}}},
        {"arp332", "arps", "3-3-2 arp", {{1201.0, 1.0, 1.51, 1.0, 4300.0, 0.002, 0.199, 0.151, 32, false, false}, 0.19, 0.5835765856339492, 0.29, 2, {GrooveKind::arp, ArpOrder::converge, ArpRhythm::r332, 3, 2, 0}}},
        {"gallop", "arps", "Gallop", {{2003.0, 0.97, 1.51, 0.71, 5300.0, 0.002, 0.149, 0.113, 32, false, false}, 0.17, 0.5835765856339492, 0.23, 1, {GrooveKind::arp, ArpOrder::pedal, ArpRhythm::gallop, 3, 1, 0}}},
        {"diverge", "arps", "Diverge", {{2999.0, 1.0, 1.51, 0.13, 11300.0, 0.002, 0.401, 0.199, 32, false, false}, 0.31, 0.5835765856339492, 0.19, 2, {GrooveKind::arp, ArpOrder::diverge, ArpRhythm::straight, 3, 2, 0}}},
        {"sinearp", "arps", "Sine arp", {{2999.0, 1.0, 0.89, 0.0, 16000.0, 0.002, 0.601, 0.113, 64, false, false}, 0.31, 0.7132104434506291, 0.17, 2, {GrooveKind::arp, ArpOrder::updown, ArpRhythm::straight, 2, 3, 0}}},
        {"slowarp", "arps", "Slow arp, wide", {{1201.0, 0.0, 1.73, 1.0, 3100.0, 0.011, 0.0, 0.503, 32, false, false}, 0.41, 0.8553172051959429, 0.13, 2, {GrooveKind::arp, ArpOrder::random, ArpRhythm::straight, 6, 2, 0}}},
        {"bloom", "arps", "Bloom arp", {{3001.0, 1.0, 1.51, 0.0, 13000.0, 0.002, 0.0, 1.3, 64, false, false}, 0.29, 0.7132104434506291, 0.11, 2, {GrooveKind::arp, ArpOrder::updown, ArpRhythm::straight, 12, 1, 0}}},
        {"triplet", "arps", "Triplet pluck", {{1301.0, 1.0, 1.51, 1.0, 6100.0, 0.002, 0.199, 0.151, 32, false, false}, 0.17, 0.5835765856339492, 0.23, 1, {GrooveKind::arp, ArpOrder::down, ArpRhythm::straight, 4, 2, 0}}},
        {"dotted", "arps", "Dotted", {{1499.0, 0.89, 1.51, 0.71, 5300.0, 0.002, 0.307, 0.211, 32, false, false}, 0.23, 0.5835765856339492, 0.43, 3, {GrooveKind::arp, ArpOrder::up, ArpRhythm::straight, 9, 2, 0}}},
    };
    return all;
}

} // namespace riemann
