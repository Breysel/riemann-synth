// The whole instrument, in plain C++: the sound, the room behind it and what plays it, on one clock.
// The plugin is a thin shell around this, and tests/render.cpp renders with it, so what is tested is what ships.
//
// The sound runs in blocks of 128 samples, as the web version's does (a browser's render quantum): settings, notes
// and the groove move once a block. Any number of samples can be asked for; the rest of a block waits for the next call.
#pragma once

#include "patch.h"
#include "player.h"
#include "room.h"
#include "synth.h"

#include <array>
#include <atomic>

namespace riemann
{

/** One writer, one reader, no lock: for what the sound tells the face. */
template <typename T, int Size> class Ring
{
  public:
    bool push(const T &v)
    {
        const int w = write.load(std::memory_order_relaxed), n = (w + 1) % Size;
        if (n == read.load(std::memory_order_acquire))
            return false;
        items[size_t(w)] = v;
        write.store(n, std::memory_order_release);
        return true;
    }
    bool pop(T &v)
    {
        const int r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire))
            return false;
        v = items[size_t(r)];
        read.store((r + 1) % Size, std::memory_order_release);
        return true;
    }

  private:
    std::array<T, size_t(Size)> items{};
    std::atomic<int> read{0}, write{0};
};

/** Where the host's song is, at the start of a call. */
struct Transport
{
    bool playing = false;
    double quarters = 0, tempo = 124; // the position in quarter notes, quarter notes a minute
    bool known = false;               // the host tells where its song is: Play's chords follow it (Player::followHost)
};

/** A note the groove (or a hand) starts, for the picture: which, in how many seconds, for how long; `at`, the synth's
    own second it starts on, and `ms`, when it is heard on the computer's clock (the plugin fills that in). */
struct Shown
{
    int midi = 69;
    float in = 0, seconds = 0;
    double at = 0, ms = 0;
};

class Instrument
{
  public:
    Instrument(const zeta::Zeros &zeros, double sampleRate) : synth(zeros, sampleRate), room(sampleRate), sr(sampleRate)
    {
        player.post = [this](const Event &e) { synth.post(e); };
        player.shown = [this](const Hit &h) { hits.push({h.midi, float(h.at - synth.seconds()), float(h.seconds), h.at}); };
    }

    Patch patch;          // what the knobs say: read at every block of 128
    double wheel = -1;    // a modulation wheel's height; under zero: the knob's
    bool smooth = true;   // off: the room's levels jump (an offline render)
    bool dry = false;     // without the room and its ceiling
    Synth synth;
    Room room;
    Player player;
    Ring<Shown, 256> hits;

    double seconds() const { return synth.seconds(); }
    /** samples already made that the next call hands out first */
    int waiting() const { return avail; }

    /** the host's position, before a call to process */
    void at(const Transport &t)
    {
        transport = t;
        since = 0;
        player.followHost = t.known;
    }

    void noteOn(const std::string &id, int midi, double v)
    {
        sync();
        player.on(id, midi, v, synth.seconds());
    }
    void noteOff(const std::string &id, bool force = false) { player.off(id, force); }
    /** what the chord button for `step` sounds with the knobs as they are now (dsp/player.h) */
    int handChord(int step, std::array<int, 5> &out)
    {
        sync();
        return player.handChord(step, out);
    }
    void allOff() { player.allOff(); }
    void play()
    {
        sync();
        player.start(synth.seconds());
    }
    void stop() { player.stop(); }

    void process(float *left, float *right, int count)
    {
        while (count > 0)
        {
            if (avail == 0)
                block();
            const int n = std::min(count, avail), from = Synth::block - avail;
            std::copy(bl + from, bl + from + n, left);
            std::copy(br + from, br + from + n, right);
            left += n;
            right += n;
            count -= n;
            avail -= n;
            since += n;
        }
    }

    void reset()
    {
        synth.reset();
        room.clear();
        player.startOver();
        avail = 0;
        hosted = false;
    }

  private:
    /** the player follows the knobs: how many notes at once, the tempo, and the groove */
    void sync()
    {
        player.cap = patch.sound.voices <= 16 ? 8 : patch.sound.voices <= 32 ? 4 : 2;
        player.tempo = transport.tempo > 0 ? transport.tempo : 124;
        // a new groove lets go of what is held and starts over, as on the face
        if (patch.groove.groove != player.set.groove)
            player.changeGroove(patch.groove.groove, synth.seconds());
        if (patch.groove.order != player.set.order)
            player.resetArp();
        player.set = patch.groove;
    }
    void block()
    {
        synth.settings = patch.sound;
        if (wheel > 0)
            synth.settings.height = wheel;
        sync();
        const double t0 = synth.seconds(), t1 = t0 + Synth::block / sr;
        if (transport.playing)
        {
            // In step with the host's song, 12 ticks a quarter note. A block plays the ticks up to and including its own
            // first sample, and they sound there. Not the ticks ahead inside the block: a chord a clip starts on a bar
            // line arrives at its own sample, after the block around it was made, and the bar line's tick would play
            // what was held before it (the last chord, or nothing). So every tick waits for the block that begins at
            // or after it; by then every note the host sent for that moment is in.
            const double perSample = player.tempo / 60 / sr, half = perSample / 2;
            const double q = transport.quarters + since * perSample, to = q + half;
            if (hosted && std::abs(to - (hostEnd + Synth::block * perSample)) < 1.0 / 24)
            {
                // the song ran on (a host's own rounding, or a position that stands still, is carried on from)
                if (to > hostEnd)
                {
                    player.host(hostEnd, to, q, t0);
                    hostEnd = to;
                }
            }
            else
            {
                // A start, or a jump (a loop's end, a click into the song). The host's buffer began `since` samples
                // ago: what was still due before that in the old place is played, then the new place from the
                // buffer's first sample on. The tick on a loop's end is the one on its start, and is played once.
                if (hosted && since <= Synth::block)
                {
                    const double edge = hostEnd + (Synth::block - since) * perSample - perSample;
                    if (edge > hostEnd)
                        player.host(hostEnd, edge, edge, t0);
                }
                if (hosted)
                    player.leavePlace();
                player.host(transport.quarters - half, to, q, t0);
                hostEnd = to;
            }
            hosted = true;
        }
        else
        {
            if (hosted)
            {
                hosted = false;
                player.leaveHost((long long)std::ceil(hostEnd * 12 - 1e-9), t0);
            }
            player.advance(t0, t1);
        }
        synth.render(bl, br);
        room.reverb = patch.reverb;
        room.echo = patch.echo;
        if (!dry)
            room.process(bl, br, Synth::block, smooth);
        avail = Synth::block;
    }

    double sr;
    Transport transport;
    long long since = 0;
    bool hosted = false;  // the host's song is running, and its position drives the grooves
    double hostEnd = 0;   // the song, in quarter notes, up to where its ticks have been played (half a sample past a block's first)
    float bl[Synth::block], br[Synth::block];
    int avail = 0;
};

} // namespace riemann
