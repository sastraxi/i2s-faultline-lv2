// Usage: i2s_faultline_test <plugin binary>. The last checks run the built plugin as a host would.
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>

#include <dlfcn.h>
#include <lv2/core/lv2.h>

#include "i2s_faultline.h"

using Signal = std::vector<float>;

namespace {
	int failures = 0;
	const float kRamps[] = { 0, 1, 2, 3 };

	void check(bool ok, const char* name, double rate = 0)
	{
		if (!ok)
			failures++;

		if (rate > 0)
			std::printf("%s  %s at %.0f Hz\n", ok ? "ok  " : "FAIL", name, rate);
		else
			std::printf("%s  %s\n", ok ? "ok  " : "FAIL", name);
	}

	Signal sine(double hz, double level, double rate, size_t count)
	{
		Signal s(count);
		for (size_t i = 0; i < count; i++)
			s[i] = static_cast<float>(level * std::sin(2 * M_PI * hz * static_cast<double>(i) / rate + 0.1));
		return s;
	}

	Signal noise(double level, size_t count)
	{
		std::minstd_rand random(1);
		std::uniform_real_distribution<float> range(-static_cast<float>(level), static_cast<float>(level));
		Signal s(count);
		for (float& x : s)
			x = range(random);
		return s;
	}

	Signal process(const Signal& in, double rate, float gain, float lag, float gate, float tone, float ramp = 0)
	{
		I2sFaultline::Processor p(rate);
		p.setControls(gain, lag, gate, tone, ramp);
		Signal out(in.size());
		p.process(in.data(), out.data(), in.size());
		return out;
	}

	Signal dcBlocked(const Signal& in, double rate)
	{
		I2sFaultline::DcBlocker block;
		block.setRate(rate);
		Signal out(in.size());
		for (size_t i = 0; i < in.size(); i++)
			out[i] = block.next(in[i]);
		return out;
	}

	// The fault as ALGORITHM.md writes it, worked out from the whole signal at once.
	std::vector<int> fault(const Signal& in, float gate, unsigned lag)
	{
		std::vector<int> negative(in.size()), out(in.size());
		for (size_t i = 0; i < in.size(); i++)
		{
			negative[i] = in[i] < (i > 0 && negative[i - 1] ? gate : -gate);
			out[i] = negative[i] - (i >= lag ? negative[i - lag] : 0);
		}
		return out;
	}

	// Every crossing, through the plugin's own detector.
	std::vector<int> everyCrossing(const Signal& in, float gate, unsigned lag)
	{
		I2sFaultline::PickedSign sign(48000);
		std::vector<int> out;
		for (float x : in)
			out.push_back(sign.next(x, gate, 0, true, lag));
		return out;
	}

	size_t countSpikes(const Signal& in, float gate, unsigned lag)
	{
		const std::vector<int> found = everyCrossing(in, gate, lag);
		return static_cast<size_t>(std::count_if(found.begin(), found.end(), [](int v) { return v != 0; }));
	}

	size_t countNonZero(const Signal& s)
	{
		return static_cast<size_t>(std::count_if(s.begin(), s.end(), [](float v) { return v != 0; }));
	}

	bool safe(const Signal& s)
	{
		for (float x : s)
			if (!(std::fabs(x) <= 1.0f))
				return false;
		return true;
	}

	double rms(const Signal& s, size_t from)
	{
		double sum = 0;
		for (size_t i = from; i < s.size(); i++)
			sum += static_cast<double>(s[i]) * s[i];
		return std::sqrt(sum / static_cast<double>(s.size() - from));
	}

	void testFault()
	{
		Signal in = noise(1, 100000);
		const Signal guitar = sine(110, 0.3, 48000, 100000);
		in.insert(in.end(), guitar.begin(), guitar.end());
		in.push_back(0.0f);
		in.push_back(-0.0f);

		I2sFaultline::PickedSign sign(48000);
		bool exact = true, previous = false;
		size_t crossings = 0;
		for (float x : in)
		{
			const bool negative = x < 0;
			const bool crossed = negative != previous;
			const float expected = crossed ? (x < 0 ? x + 1 : x - 1) : x;
			exact &= x + static_cast<float>(sign.next(x, 0, 0, true, 1)) == expected;
			crossings += crossed;
			previous = negative;
		}
		check(exact && crossings > 1000, "With every crossing picked, it is exactly the real fault at full height, lag 1, gate off");
	}

	void testLag()
	{
		bool pulses = true;
		for (unsigned lag : { 1u, 6u, 64u })
		{
			I2sFaultline::PickedSign sign(48000);
			for (int i = 0; i < 100; i++)
				sign.next(0.5f, 0, 0, true, lag);
			for (unsigned i = 0; i < 100; i++)
				pulses &= sign.next(-0.5f, 0, 0, true, lag) == (i < lag ? 1 : 0);
			for (unsigned i = 0; i < 100; i++)
				pulses &= sign.next(0.5f, 0, 0, true, lag) == (i < lag ? -1 : 0);
		}
		check(pulses, "Pulses last exactly 1, 6 and 64 samples");

		const Signal in = noise(1, 50000);
		bool delayed = true;
		for (float gate : { 0.0f, 0.2f })
			for (unsigned lag : { 1u, 6u, 64u })
				delayed &= everyCrossing(in, gate, lag) == fault(in, gate, lag);
		check(delayed, "Overlapping crossings match neg[n] - neg[n - lag]");
	}

	void testGate()
	{
		const Signal hiss = noise(0.0019, 48000); // -54 dB is 0.001995
		check(countSpikes(hiss, 0, 1) > 10000, "Hiss causes spikes with the gate off");
		check(countSpikes(hiss, std::pow(10.0f, -54.0f / 20), 1) == 0, "Hiss below the gate causes none");

		const float spiky = static_cast<float>(rms(process(hiss, 48000, 24, 6, -90, 20000), 0));
		const float quiet = static_cast<float>(rms(process(hiss, 48000, 24, 6, -48, 20000), 0));
		check(spiky > 0.1f && quiet < 0.002f, "The Gate control does the same through the whole effect");
	}

	void testRate(double rate)
	{
		const size_t second = static_cast<size_t>(rate);

		const Signal in = sine(220, 0.5, rate, second);
		const Signal blocked = dcBlocked(in, rate);
		bool exact = true;
		for (float ramp : kRamps)
			for (float gain : { 6.0f, 13.0f, 24.0f })
				for (float gate : { -90.0f, -54.0f })
					for (unsigned lag : { 1u, 6u, 64u })
					{
						Signal expected(in.size());
						const float level = gate > -90 ? std::pow(10.0f, gate / 20) : 0.0f;
						const float height = I2sFaultline::spikeHeight(gain, lag);
						const std::vector<int> spikes = fault(blocked, level, lag);
						for (size_t i = 0; i < in.size(); i++)
							expected[i] = I2sFaultline::softLimit(blocked[i] + height * static_cast<float>(spikes[i]));
						exact &= process(in, rate, gain, static_cast<float>(lag), gate, 20000, ramp) == expected;
					}
		check(exact, "From 6 dB up, every ramp is exactly the fault at its height", rate);

		bool clean = true;
		for (float ramp : kRamps)
			clean &= process(in, rate, 0, 6, -90, 20000, ramp) == blocked;
		check(clean, "Gain 0 with Tone open changes nothing past the DC filter", rate);

		const auto gain = [&](double hz, float tone) {
			return 20 * std::log10(rms(process(sine(hz, 0.5, rate, second), rate, 0, 1, -54, tone), second / 2) / (0.5 / std::sqrt(2.0)));
		};
		check(std::fabs(gain(1000, 1000) + 3.01) < 0.1 && std::fabs(gain(100, 1000)) < 0.3, "Tone is 3 dB down at its frequency", rate);
		check(gain(4000, 1000) < -23.5, "Tone falls 12 dB per octave", rate);
		check(std::fabs(gain(82, 20000)) < 0.5, "Low E passes", rate);

		const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
		Signal bad = noise(1, second / 4);
		for (size_t i = 0; i < bad.size(); i += 97)
			bad[i] = i % 5 == 0 ? nan : i % 5 == 1 ? inf : i % 5 == 2 ? -inf : i % 5 == 3 ? 3e38f : 1e-40f;
		const Signal signals[] = { noise(1, second / 4), sine(110, 1, rate, second / 4), sine(110, 900, rate, second / 4), Signal(second / 4, 0.0f), Signal(second / 4, 1.0f), Signal(second / 4, -1.0f), bad };
		bool bounded = true;
		for (float setting : { 0.1f, 3.0f, 5.9f, 24.0f })
			for (float ramp : kRamps)
				for (float lag : { 1.0f, 64.0f })
					for (float gate : { -90.0f, -30.0f })
						for (float tone : { 500.0f, 20000.0f })
							for (const Signal& s : signals)
								bounded &= safe(process(s, rate, setting, lag, gate, tone, ramp));
		check(bounded, "Output stays finite and within 1", rate);

		Signal afterBad = bad;
		afterBad.insert(afterBad.end(), in.begin(), in.end());
		const Signal recovered = process(afterBad, rate, 0, 1, -54, 5000);
		check(std::fabs(rms(recovered, bad.size() + second / 2) - 0.5 / std::sqrt(2.0)) < 0.01, "Sound returns after bad input", rate);
	}

	void testControls()
	{
		const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
		bool bounded = true;
		for (float v : { nan, inf, -inf, 1e9f, -1e9f, 0.0f })
			bounded &= safe(process(noise(1, 5000), 48000, v, v, v, v, v));
		check(bounded, "Bad knob values are safe");

		// The height at the ends of the knob, against the numbers it was tuned with.
		check(std::fabs(I2sFaultline::spikeHeight(24, 1) - 1.03f) < 0.01f && std::fabs(I2sFaultline::spikeHeight(21, 6) - 0.298f) < 0.002f
			&& I2sFaultline::spikeHeight(0, 6) == 0, "Spikes are full scale at 24 dB and lag 1");
	}

	// The spikes alone, with no smoothing.
	Signal spikes(const Signal& in, float gain, float lag, float gate, float ramp, double rate = 48000)
	{
		I2sFaultline::Spikes s(rate);
		s.setControls(gain, lag, gate, ramp);
		s.jump();
		Signal out(in.size());
		for (size_t i = 0; i < in.size(); i++)
			out[i] = s.next(in[i], 1);
		return out;
	}

	void testRamps()
	{
		using namespace I2sFaultline;
		bool selects = true, falls = true, silent = true;

		for (float gate : { -54.0f, -40.0f, -90.0f })
		{
			float last = 0;
			for (float gain = 0.25f; gain < kSplitEndDb; gain += 0.1f)
			{
				const float threshold = tipsThresholdDb(gain, gate);
				falls &= threshold <= last && threshold > gate && threshold <= -22.39f;
				last = threshold;

				// Finely sampled, so its peaks reach the level asked for.
				// With the gate off, the curve is lowered to end at exactly 0.
				const float level = fromDb(threshold) - (gate > kGateOffDb ? 0.0f : fromDb(kGateOffDb));
				const Signal under = sine(480, 0.95 * level, 96000, 9600), over = sine(480, 1.05 * level, 96000, 9600);
				silent &= countNonZero(spikes(under, gain, 1, gate, kTipsInward)) == 0;
				// 48 cycles, with four half-height spikes each.
				selects &= std::abs(static_cast<int>(countNonZero(spikes(over, gain, 1, gate, kTipsInward))) - 192) <= 2;
			}
			falls &= std::fabs(tipsThresholdDb(5.9999f, gate) - gate) < 0.1f;
		}
		check(falls, "Tips Inward: the threshold falls from -22.4 dBFS to Gate");
		check(silent && selects, "Tips Inward: only swings past the threshold spike");

		bool none = true;
		for (float ramp : kRamps)
			for (float gate : { -54.0f, -90.0f })
				none &= countNonZero(spikes(sine(110, 1, 48000, 48000), 0, 6, gate, ramp)) == 0;
		check(none, "Gain 0 has no spikes, whatever the ramp");
	}

	// A tone whose level changes as it goes. `level` takes seconds.
	template <typename Level>
	Signal tone(double hz, double seconds, double rate, Level level)
	{
		Signal s = sine(hz, 1, rate, static_cast<size_t>(seconds * rate));
		for (size_t i = 0; i < s.size(); i++)
			s[i] *= static_cast<float>(level(static_cast<double>(i) / rate));
		return s;
	}

	size_t spikesBetween(const Signal& s, double from, double to, double rate = 48000)
	{
		return countNonZero(Signal(s.begin() + static_cast<long>(from * rate), s.begin() + static_cast<long>(to * rate)));
	}

	// Each ramp picks what its name says. A lag of 1 makes every spike one sample long.
	void testPicks()
	{
		using namespace I2sFaultline;

		for (double rate : { 44100.0, 48000.0, 96000.0 })
		{
			const auto steep = [&](double hz, double level) { return countNonZero(spikes(sine(hz, level, rate, static_cast<size_t>(rate)), 1.5f, 1, -54, kSteepestFirst, rate)); };
			check(steep(1000, 0.05) > 1900 && steep(100, 0.2) == 0, "Steepest First: a quiet high note goes before a loud low one", rate);

			// A loud phrase and a quiet one, each dying away.
			const Signal phrases = spikes(tone(200, 4, rate, [](double t) { return (t < 2 ? 0.2 : 0.03) * std::exp(-std::fmod(t, 2.0) / 0.1); }), 2.5f, 1, -54, kTopOfThePhrase, rate);
			check(spikesBetween(phrases, 0, 0.05, rate) > 15 && spikesBetween(phrases, 0.25, 2, rate) == 0 && spikesBetween(phrases, 2.004, 2.03, rate) > 3 && spikesBetween(phrases, 2.2, 4, rate) == 0,
				"Top of the Phrase: the start of a quiet phrase counts as much as a loud one", rate);
		}

		const auto rolled = [](double level) { return spikes(sine(200, level, 48000, 240000), 1.5f, 1, -54, kLoadedDice); };
		const size_t loud = countNonZero(rolled(0.05)), soft = countNonZero(rolled(0.03));
		check(loud > 1100 && loud < 1500 && soft > 300 && soft < 700, "Loaded Dice: any swing may spike, and loud ones do more often");
		check(rolled(0.05) == rolled(0.05), "Loaded Dice: the same take rolls the same way twice");
	}

	// Pins which crossings spike, so tidying the code can't change the sound.
	void testPattern()
	{
		uint32_t seed = 1, hash = 2166136261u;
		Signal in(96000);
		int level = 0;
		for (int i = 0; i < static_cast<int>(in.size()); i++)
		{
			if (i % 240 == 0)
			{
				seed = seed * 1664525u + 1013904223u;
				level = static_cast<int>(seed >> 20);
			}
			const int phase = i % 240;
			in[static_cast<size_t>(i)] = static_cast<float>(level * (phase < 120 ? phase - 60 : 180 - phase)) / 1966080.0f;
		}
		for (float ramp : kRamps)
			for (float gain : { 0.5f, 2.0f, 4.0f, 5.5f, 5.95f, 9.0f })
				for (float x : spikes(in, gain, 6, -54, ramp))
					hash = (hash ^ static_cast<uint32_t>(std::lround(2 * x / I2sFaultline::spikeHeight(gain, 6)) + 2)) * 16777619u;
		check(hash == 2922071675u, "Every ramp spikes where it always has");
		if (hash != 2922071675u)
			std::printf("      pattern %u\n", hash);
	}

	// Turning a knob or changing ramp may start or end spikes, but mustn't add a click of its own.
	void testNoClicks()
	{
		constexpr size_t count = 96000, block = 64;
		const Signal in = sine(110, 0.2, 48000, count);

		const auto sweep = [&](auto controls, const char* name) {
			I2sFaultline::Spikes s(48000);
			const float smoothing = static_cast<float>(1 - std::exp(-1 / 480.0));
			float worstQuiet = 0, worstStep = 0, last = 0, tallest = 0;
			for (size_t i = 0; i < count; i++)
			{
				if (i % block == 0)
				{
					const auto [gain, ramp] = controls(static_cast<float>(i) / count);
					s.setControls(gain, 64, -54, ramp);
					tallest = std::max(tallest, I2sFaultline::spikeHeight(gain, 64));
					if (i == 0)
						s.jump();
				}
				const float now = s.next(in[i], smoothing);
				const float step = std::fabs(now - last);
				last = now;
				// The first quarter of a swing holds every edge; after its peak nothing should happen.
				const float quarter = std::fmod(static_cast<float>(i) * 110.0f / 48000.0f + 0.1f / 6.2831853f, 0.5f);
				if (quarter > 0.27f && quarter < 0.44f)
					worstQuiet = std::max(worstQuiet, step);
				worstStep = std::max(worstStep, step);
			}
			check(worstQuiet < 0.01f * tallest && worstStep <= tallest * 1.001f, name);
		};

		for (float ramp : kRamps)
		{
			sweep([ramp](float t) { return std::pair(4 + 4 * t, ramp); }, "Sweeping Gain up through 6 dB adds no clicks");
			sweep([ramp](float t) { return std::pair(8 - 4 * t, ramp); }, "Sweeping Gain down through 6 dB adds no clicks");
			sweep([ramp](float t) { return std::pair(std::fmod(t * 50, 2.0f) < 1 ? 5.0f : 7.0f, ramp); }, "Jumping across 6 dB adds no clicks");
		}
		for (float gain : { 3.0f, 5.0f, 5.95f, 12.0f })
			sweep([gain](float t) { return std::pair(gain, std::fmod(t * 71, 4.0f)); }, "Changing ramp adds no clicks");
	}

	void testPlugin(const char* path)
	{
		void* library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
		if (!library)
		{
			std::printf("%s\n", dlerror());
			check(false, "The plugin loads");
			return;
		}
		const auto entry = reinterpret_cast<LV2_Descriptor_Function>(dlsym(library, "lv2_descriptor"));
		const LV2_Descriptor* plugin = entry(0);
		check(plugin && !entry(1), "The plugin loads and describes itself once");

		const LV2_Feature* features[] = { nullptr };
		// Knobs move every 1024 frames; only the blocks in between differ.
		const auto render = [&](const Signal& in, const std::vector<uint32_t>& blocks, bool inPlace) {
			LV2_Handle handle = plugin->instantiate(plugin, 48000, "", features);
			Signal out = in;
			float gain = 12, lag = 6, gate = -54, tone = 5000, ramp = 0;
			float* controls[] = { &gain, &lag, &gate, &tone, &ramp };
			for (uint32_t i = 0; i < 5; i++)
				plugin->connect_port(handle, 2 + i, controls[i]);
			plugin->activate(handle);

			size_t done = 0, block = 0;
			while (done < in.size())
			{
				const size_t section = done / 1024;
				gain = static_cast<float>(section % 7) * 2;
				ramp = static_cast<float>(section % 4);
				lag = section % 2 == 0 ? 6 : 64;
				tone = section % 5 == 0 ? 20000.0f : 700.0f;
				const size_t left = std::min(in.size(), (section + 1) * 1024) - done;
				const uint32_t count = static_cast<uint32_t>(std::min<size_t>(left, blocks[block++ % blocks.size()]));
				plugin->connect_port(handle, 0, inPlace ? out.data() + done : const_cast<float*>(in.data() + done));
				plugin->connect_port(handle, 1, out.data() + done);
				plugin->run(handle, count);
				done += count;
			}
			plugin->cleanup(handle);
			return out;
		};

		Signal in = sine(110, 0.3, 48000, 48000);
		const Signal hiss = noise(0.01, in.size());
		for (size_t i = 0; i < in.size(); i++)
			in[i] += hiss[i];
		const Signal whole = render(in, { 1024 }, false);
		check(safe(whole) && rms(whole, 0) > 0.05, "The plugin makes sound");
		check(render(in, { 64 }, false) == whole && render(in, { 1 }, false) == whole && render(in, { 0, 7, 128, 1, 0, 333 }, false) == whole,
			"Any split into blocks sounds the same, with knobs moving");
		check(render(in, { 64 }, true) == whole, "In-place buffers sound the same");
		dlclose(library);
	}
}

int main(int argc, char** argv)
{
	testFault();
	testLag();
	testGate();
	testControls();
	testRamps();
	testPicks();
	testPattern();
	testNoClicks();

	for (double rate : { 32000.0, 44100.0, 48000.0, 96000.0, 192000.0 })
		testRate(rate);

	if (argc > 1)
		testPlugin(argv[1]);
	else
		check(false, "No plugin binary given");

	std::printf("%d failed\n", failures);
	return failures != 0;
}
