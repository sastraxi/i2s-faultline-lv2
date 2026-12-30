#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace I2sFaultline {
	constexpr float kGateOffDb = -90.0f;
	constexpr float kToneOpenHz = 20000.0f;

	// Clamps, and turns NaN into lo.
	inline float clampTo(float value, float lo, float hi)
	{
		return value >= lo ? std::min(value, hi) : lo;
	}

	// +1 or -1 while the sign from `lag` samples ago is out of date, otherwise 0.
	class HeldSign
	{
	public:
		float next(float x, float gate, unsigned lag)
		{
			negative = x < (negative ? gate : -gate);
			const int stale = (history >> (lag - 1)) & 1;
			history = (history << 1) | static_cast<uint64_t>(negative);
			return static_cast<float>(static_cast<int>(negative) - stale);
		}

	private:
		bool negative = false;
		uint64_t history = 0; // one bit per past sample, newest lowest: 64 is the longest lag
	};

	class Smoothed
	{
	public:
		float value = 0;

		void setTarget(float t) { target = t; }
		void jump() { value = target; }
		bool moving() const { return value != target; }

		void step(float coefficient)
		{
			const float next = value + (target - value) * coefficient;
			// Rounding can stop it just short of the target.
			value = next == value || std::fabs(target - next) < 1e-5f ? target : next;
		}

	private:
		float target = 0;
	};

	// One pole, so silence after a note decays without crossing zero again.
	class DcBlocker
	{
	public:
		void setRate(double rate)
		{
			const double g = std::tan(M_PI * 25.0 / rate);
			gain = static_cast<float>(g / (1.0 + g));
		}

		float next(float x)
		{
			const float v = (x - state) * gain;
			const float low = v + state;
			state = low + v;
			return x - low;
		}

	private:
		float gain = 0, state = 0;
	};

	// Second-order Butterworth. This form stays stable while its cutoff moves.
	class LowPass
	{
	public:
		void setCutoff(float g)
		{
			a1 = 1.0f / (1.0f + g * (g + 1.41421356f));
			a2 = g * a1;
			a3 = g * a2;
		}

		float next(float x)
		{
			const float v3 = x - s2;
			const float v1 = a1 * s1 + a2 * v3;
			const float v2 = s2 + a2 * s1 + a3 * v3;
			s1 = 2.0f * v1 - s1;
			s2 = 2.0f * v2 - s2;
			return v2;
		}

	private:
		float a1 = 0, a2 = 0, a3 = 0, s1 = 0, s2 = 0;
	};

	inline float softLimit(float x)
	{
		constexpr float knee = 0.9f;
		const float level = std::fabs(x);

		if (level <= knee)
			return x;

		const float over = (level - knee) / (1.0f - knee);
		return std::copysign(std::min(knee + (1.0f - knee) * over / (1.0f + over), 1.0f), x);
	}

	class Processor
	{
	public:
		explicit Processor(double sampleRate)
			: rate(sampleRate), smoothing(static_cast<float>(1.0 - std::exp(-1.0 / (0.01 * sampleRate))))
		{
			reset();
		}

		void reset()
		{
			dcBlocker = {};
			dcBlocker.setRate(rate);
			heldSign = {};
			lowPass = {};
			settled = false;
		}

		void setControls(float spikeHeight, float lagSamples, float gateDb, float toneHz)
		{
			spike.setTarget(clampTo(spikeHeight, 0.0f, 1.0f));
			lag = static_cast<unsigned>(std::lround(clampTo(lagSamples, 1.0f, 64.0f)));

			if (gateDb != lastGateDb)
			{
				const float db = clampTo(gateDb, kGateOffDb, -30.0f);
				gate = db > kGateOffDb ? std::pow(10.0f, db / 20.0f) : 0.0f;
				lastGateDb = gateDb;
			}

			if (toneHz != lastToneHz)
			{
				const float hz = clampTo(toneHz, 500.0f, kToneOpenHz);
				cutoff.setTarget(static_cast<float>(std::tan(M_PI * std::min<double>(hz / rate, 0.49))));
				filtered.setTarget(hz < kToneOpenHz ? 1.0f : 0.0f);
				lastToneHz = toneHz;
			}

			if (!settled)
			{
				spike.jump();
				cutoff.jump();
				filtered.jump();
				lowPass.setCutoff(cutoff.value);
				settled = true;
			}
		}

		// in and out may be the same buffer.
		void process(const float* in, float* out, size_t count)
		{
			for (size_t i = 0; i < count; i++)
			{
				if (spike.moving())
					spike.step(smoothing);

				if (filtered.moving())
					filtered.step(smoothing);

				if (cutoff.moving())
				{
					cutoff.step(smoothing);
					lowPass.setCutoff(cutoff.value);
				}

				// Also catches NaN. Past +60 dBFS it is a broken input, not a loud one.
				const float input = std::fabs(in[i]) <= 1000.0f ? in[i] : 0.0f;
				const float x = dcBlocker.next(input);
				const float broken = x + spike.value * heldSign.next(x, gate, lag);
				const float toned = lowPass.next(broken);
				out[i] = softLimit(broken + filtered.value * (toned - broken));
			}
		}

	private:
		double rate;
		float smoothing;
		bool settled = false;

		Smoothed spike, cutoff, filtered;
		unsigned lag = 1;
		float gate = 0;
		float lastGateDb = NAN, lastToneHz = NAN;

		DcBlocker dcBlocker;
		HeldSign heldSign;
		LowPass lowPass;
	};
}
