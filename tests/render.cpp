// Renders a preset to a file with the plugin's own sound code, the way the web version's render() does it
// (web/riemann-synth.js), so the two can be compared sample by sample: tests/parity.mjs.
//
//   render <zeros.f32> <out.f32> preset=<id> [height=<h>] [bars=<n>] [notes=<file>] [seconds=<s>] [room=0|1] [events=<file>] [rate=<hz>]
//
// out.f32: the left channel, then the right, as 32-bit floats at 48 kHz, or at `rate` (for the room at other rates).
// notes: lines "on <id> <hz> <loudness> <at>" and "off <id> <at>". events: what the groove played, one line a message,
// for comparing the grooves alone.
#include "../dsp/instrument.h"
#include "../dsp/presets.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>

using namespace riemann;

static std::vector<char> slurp(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int main(int argc, char **argv)
{
    if (argc < 4)
    {
        std::cerr << "render <zeros.f32> <out.f32> preset=<id> [bars=<n>] [notes=<file>] [seconds=<s>] [room=0|1] [events=<file>]\n";
        return 2;
    }
    std::map<std::string, std::string> arg;
    for (int i = 3; i < argc; ++i)
    {
        const std::string a = argv[i];
        const auto eq = a.find('=');
        arg[a.substr(0, eq)] = eq == std::string::npos ? "" : a.substr(eq + 1);
    }
    const auto bytes = slurp(argv[1]);
    const zeta::Zeros zeros = zeta::Zeros::fromBytes(bytes.data(), bytes.size());
    if (zeros.zeta.empty())
    {
        std::cerr << "no zeros in " << argv[1] << "\n";
        return 2;
    }
    const Preset *preset = nullptr;
    for (auto &p : presets())
        if (arg["preset"] == p.id)
            preset = &p;
    if (!preset)
    {
        std::cerr << "no preset " << arg["preset"] << "\n";
        return 2;
    }
    const double sr = arg.count("rate") ? std::atof(arg["rate"].c_str()) : 48000, S16 = 60.0 / 124 / 4, TK = S16 / 3;
    const int bars = arg.count("bars") ? std::atoi(arg["bars"].c_str()) : 0;
    const bool room = !arg.count("room") || arg["room"] != "0";
    Patch p = preset->patch;
    if (arg.count("height")) // a preset somewhere else on the line: the low range has its own rule
        p.sound.height = std::atof(arg["height"].c_str());

    Instrument inst(zeros, sr);
    inst.patch = p;
    inst.smooth = false;
    inst.dry = !room;
    inst.synth.settings = p.sound;
    inst.synth.reset();
    if (room)
    {
        inst.room.setHall(hallSeconds(p.size));
        inst.room.setEcho(p.etime, S16);
    }

    // the notes: from a file, or the preset's groove over the chords, as the web version's render lines them up
    std::vector<Event> events;
    if (arg.count("notes"))
    {
        std::ifstream f(arg["notes"]);
        std::string line;
        while (std::getline(f, line))
        {
            std::istringstream in(line);
            std::string kind;
            Event e;
            in >> kind >> e.id;
            if (kind == "on")
                in >> e.f >> e.v >> e.at;
            else
            {
                e.kind = Event::off;
                in >> e.at;
            }
            events.push_back(e);
        }
    }
    else
    {
        Player groove;
        groove.set = p.groove;
        groove.tempo = 124;
        groove.cap = p.sound.voices <= 16 ? 8 : p.sound.voices <= 32 ? 4 : 2;
        groove.seedRandom(7);
        groove.post = [&](const Event &e) { events.push_back(e); };
        for (long long n = 0; n < bars * 48; ++n)
        {
            groove.step(n, groove.chord(groove.progression[size_t((n / 48) % (long long)groove.progression.size())]), false, true, 0.05 + double(n) * TK);
        }
    }
    if (arg.count("events"))
    {
        std::ofstream f(arg["events"]);
        f.precision(17);
        for (auto &e : events)
            if (e.kind == Event::on)
                f << "on " << e.id << " " << e.f << " " << e.v << " " << e.at << "\n";
            else
                f << "off " << e.id << " " << e.at << "\n";
    }
    for (auto &e : events)
        inst.synth.post(e);

    const double length = arg.count("seconds") ? std::atof(arg["seconds"].c_str()) : bars * 48 * TK + std::min(4.0, p.sound.release + (room ? hallSeconds(p.size) * 0.6 : 0)) + 0.3;
    const long long frames = std::llround(length * sr);
    std::vector<float> left(size_t(frames + Synth::block)), right(size_t(frames + Synth::block));
    for (long long at = 0; at < frames; at += Synth::block)
        inst.process(&left[size_t(at)], &right[size_t(at)], Synth::block);
    std::ofstream out(argv[2], std::ios::binary);
    out.write(reinterpret_cast<const char *>(left.data()), std::streamsize(frames * 4));
    out.write(reinterpret_cast<const char *>(right.data()), std::streamsize(frames * 4));
    return 0;
}
