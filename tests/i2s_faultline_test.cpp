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

	Signal process(const Signal& in, double rate, float spike, float lag, float gate, float tone)
	{
		I2sFaultline::Processor p(rate);
		p.setControls(spike, lag, gate, tone);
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

	size_t countSpikes(const Signal& in, float gate, unsigned lag)
	{
		I2sFaultline::HeldSign sign;
		size_t count = 0;
		for (float x : in)
			count += sign.next(x, gate, lag) != 0;
		return count;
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

		I2sFaultline::HeldSign sign;
		bool exact = true, previous = false;
		size_t crossings = 0;
		for (float x : in)
		{
			const bool negative = x < 0;
			const bool crossed = negative != previous;
			const float expected = crossed ? (x < 0 ? x + 1 : x - 1) : x;
			exact &= x + 1.0f * sign.next(x, 0, 1) == expected;
			crossings += crossed;
			previous = negative;
		}
		check(exact && crossings > 1000, "HeldSign is exactly the real fault at spike 1, lag 1, gate off");
	}

	void testLag()
	{
		bool pulses = true;
		for (unsigned lag : { 1u, 6u, 64u })
		{
			I2sFaultline::HeldSign sign;
			for (int i = 0; i < 100; i++)
				sign.next(0.5f, 0, lag);
			for (unsigned i = 0; i < 100; i++)
				pulses &= sign.next(-0.5f, 0, lag) == (i < lag ? 1.0f : 0.0f);
			for (unsigned i = 0; i < 100; i++)
				pulses &= sign.next(0.5f, 0, lag) == (i < lag ? -1.0f : 0.0f);
		}
		check(pulses, "Pulses last exactly 1, 6 and 64 samples");

		const Signal in = noise(1, 50000);
		bool delayed = true;
		for (unsigned lag : { 1u, 64u })
		{
			I2sFaultline::HeldSign sign;
			for (size_t i = 0; i < in.size(); i++)
			{
				const int old = i >= lag && in[i - lag] < 0;
				delayed &= sign.next(in[i], 0, lag) == static_cast<float>((in[i] < 0) - old);
			}
		}
		check(delayed, "Overlapping crossings match neg[n] - neg[n - lag]");
	}

	void testGate()
	{
		const Signal hiss = noise(0.0019, 48000); // -54 dB is 0.001995
		check(countSpikes(hiss, 0, 1) > 10000, "Hiss causes spikes with the gate off");
		check(countSpikes(hiss, std::pow(10.0f, -54.0f / 20), 1) == 0, "Hiss below the gate causes none");

		const float spiky = static_cast<float>(rms(process(hiss, 48000, 1, 6, -90, 20000), 0));
		const float quiet = static_cast<float>(rms(process(hiss, 48000, 1, 6, -48, 20000), 0));
		check(spiky > 0.1f && quiet < 0.002f, "The Gate control does the same through the whole effect");
	}

	void testRate(double rate)
	{
		const size_t second = static_cast<size_t>(rate);

		const Signal in = sine(220, 0.5, rate, second);
		const Signal blocked = dcBlocked(in, rate);
		check(process(in, rate, 0, 6, -54, 20000) == blocked, "Spike 0 with Tone open changes nothing past the DC filter", rate);

		Signal fault(in.size());
		I2sFaultline::HeldSign sign;
		for (size_t i = 0; i < in.size(); i++)
			fault[i] = I2sFaultline::softLimit(blocked[i] + sign.next(blocked[i], 0, 1));
		check(process(in, rate, 1, 1, -90, 20000) == fault, "The Real Fault adds nothing else but the limiter", rate);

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
		bool bounded = true;
		for (float lag : { 1.0f, 6.0f, 64.0f })
			for (float gate : { -90.0f, -30.0f })
				for (float tone : { 500.0f, 5000.0f, 20000.0f })
					for (const Signal& s : { noise(1, second / 4), sine(110, 1, rate, second / 4), sine(110, 900, rate, second / 4), Signal(second / 4, 0.0f), Signal(second / 4, 1.0f), Signal(second / 4, -1.0f), bad })
						bounded &= safe(process(s, rate, 1, lag, gate, tone));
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
			bounded &= safe(process(noise(1, 5000), 48000, v, v, v, v));
		check(bounded, "Bad knob values are safe");

		I2sFaultline::Processor turned(48000), still(48000);
		const Signal silence(10, 0.0f), low(64, -0.5f);
		Signal out(64), clean(64);
		turned.setControls(0, 64, -90, 20000);
		still.setControls(0, 64, -90, 20000);
		turned.process(silence.data(), out.data(), silence.size());
		still.process(silence.data(), clean.data(), silence.size());
		turned.setControls(1, 64, -90, 20000);
		turned.process(low.data(), out.data(), low.size());
		still.process(low.data(), clean.data(), low.size());
		float height = 0, step = 0;
		for (size_t i = 0; i < low.size(); i++)
		{
			step = std::max(step, std::fabs(out[i] - clean[i] - height));
			height = out[i] - clean[i];
		}
		check(step < 0.01f && height > 0.1f, "Spike fades to its new height");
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
			float spike = 0.3f, lag = 6, gate = -54, tone = 5000;
			float* controls[] = { &spike, &lag, &gate, &tone };
			for (uint32_t i = 0; i < 4; i++)
				plugin->connect_port(handle, 2 + i, controls[i]);
			plugin->activate(handle);

			size_t done = 0, block = 0;
			while (done < in.size())
			{
				const size_t section = done / 1024;
				spike = section % 3 == 0 ? 0.3f : 1.0f;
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

	for (double rate : { 32000.0, 44100.0, 48000.0, 96000.0, 192000.0 })
		testRate(rate);

	if (argc > 1)
		testPlugin(argv[1]);
	else
		check(false, "No plugin binary given");

	std::printf("%d failed\n", failures);
	return failures != 0;
}
