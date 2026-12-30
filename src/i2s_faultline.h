#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace I2sFaultline {
	constexpr float kGateOffDb = -90.0f;
	constexpr float kToneOpenHz = 20000.0f;
	constexpr float kMaxGainDb = 24.0f;

	// Below this gain, Gain chooses which crossings spike; above it, how tall every spike is.
	constexpr float kAllSpikeDb = 6.0f;

	// Split thresholds never quite become the real fault, so just before they meet it takes over.
	constexpr float kSplitEndDb = 5.89f;

	// How the spikes come in. Same values as the TTL.
	enum Ramp { kGateOpens, kBigSwingsFirst, kTipsInward, kRampCount };

	inline float fromDb(float db)
	{
		return std::pow(10.0f, db / 20.0f);
	}

	// Clamps, and turns NaN into lo.
	inline float clampTo(float value, float lo, float hi)
	{
		return value >= lo ? std::min(value, hi) : lo;
	}

	// Level in dBFS a crossing has to reach to spike, at a gain below kAllSpikeDb.
	// Fitted by ear and measurement for a Gate of -54: smoother curves changed which crossings spike.
	inline float rampThresholdDb(Ramp ramp, float gainDb, float gateDb)
	{
		constexpr float fittedGateDb = -54.0f, startDb = -22.4f;
		constexpr int count = 14;
		constexpr float gains[count] = { 0, 0.25f, 0.5f, 1, 1.5f, 2, 2.5f, 3, 3.5f, 4, 4.5f, 5, 5.5f, 6 };
		constexpr float levels[kRampCount][count] = {
			{ -22.4f, -22.4f, -27.0f, -28.5f, -31.0f, -32.9f, -34.5f, -36.0f, -38.0f, -39.9f, -42.2f, -44.8f, -48.2f, -54.0f },
			{ -22.4f, -22.4f, -25.0f, -27.4f, -29.5f, -31.3f, -33.1f, -34.8f, -36.5f, -38.3f, -40.3f, -42.9f, -46.2f, -54.0f },
			{ -22.4f, -23.9f, -26.1f, -28.8f, -31.0f, -33.1f, -35.0f, -37.0f, -39.1f, -41.4f, -44.2f, -48.1f, -53.0f, -54.0f }
		};

		if (gainDb >= kAllSpikeDb)
			return gateDb;

		int i = 1;
		while (gainDb > gains[i])
			i++;

		const float* level = levels[ramp];
		const float fitted = level[i - 1] + (level[i] - level[i - 1]) * (gainDb - gains[i - 1]) / (gains[i] - gains[i - 1]);
		return gateDb + (fitted - fittedGateDb) / (startDb - fittedGateDb) * (startDb - gateDb);
	}

	// Loudness follows Gain, not Lag. At full gain and a lag of 1, spikes are full scale.
	inline float spikeHeight(float gainDb, unsigned lag)
	{
		const float fadeIn = std::min(gainDb / 0.25f, 1.0f);
		const float power = std::pow(10.0f, std::max(gainDb, kAllSpikeDb) / 10.0f) - 1.0f;
		return fadeIn * 0.0653f * std::sqrt(power / static_cast<float>(lag));
	}

	// +1 or -1 while the sign from `lag` samples ago is out of date, otherwise 0.
	class SignHistory
	{
	public:
		explicit SignHistory(bool negative = false) : past(negative ? ~uint64_t{ 0 } : 0) {}

		int next(bool negative, unsigned lag)
		{
			const int stale = (past >> (lag - 1)) & 1;
			past = (past << 1) | static_cast<uint64_t>(negative);
			return static_cast<int>(negative) - stale;
		}

	private:
		uint64_t past; // one bit per sample, newest lowest: 64 is the longest lag
	};

	// The real fault, with hysteresis.
	class HeldSign
	{
	public:
		int next(float x, float gate, unsigned lag)
		{
			negative = x < (negative ? gate : -gate);
			return history.next(negative, lag);
		}

	private:
		bool negative = false;
		SignHistory history;
	};

	// The same, but a crossing only counts if the swing before it was louder than the threshold.
	class SwingGatedSign
	{
	public:
		int next(float x, float gate, float threshold, bool all, unsigned lag)
		{
			const bool was = negative;
			negative = x < (negative ? gate : -gate);
			const bool crossed = negative != was;
			const bool counts = crossed && (all || peak > threshold);
			const float level = std::fabs(x);
			peak = crossed ? level : std::max(peak, level);

			falls = (falls << 1) | static_cast<uint64_t>(counts && negative);
			rises = (rises << 1) | static_cast<uint64_t>(counts && was);
			const uint64_t window = ~uint64_t{ 0 } >> (64 - lag);
			return std::popcount(falls & window) - std::popcount(rises & window);
		}

	private:
		bool negative = false;
		float peak = 0;
		uint64_t falls = 0, rises = 0; // counted crossings, one bit per sample, newest lowest
	};

	// Two half-height faults, either side of zero, that meet there as the threshold falls.
	class SplitSign
	{
	public:
		float next(float x, float threshold, unsigned lag)
		{
			return 0.5f * static_cast<float>(upper.next(x < threshold, lag) + lower.next(x < -threshold, lag));
		}

	private:
		SignHistory upper{ true }; // silence is below the upper threshold
		SignHistory lower;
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

	// The spikes alone, to be added to the sound.
	class Spikes
	{
	public:
		void setControls(float gainDb, float lagSamples, float gateDb, float rampChoice)
		{
			if (gainDb == lastGain && lagSamples == lastLag && gateDb == lastGate && rampChoice == lastRamp)
				return;

			lastGain = gainDb;
			lastLag = lagSamples;
			lastGate = gateDb;
			lastRamp = rampChoice;

			const float gain = clampTo(gainDb, 0.0f, kMaxGainDb);
			const float gateLevel = clampTo(gateDb, kGateOffDb, -30.0f);
			const float gateOffset = gateLevel > kGateOffDb ? 0.0f : fromDb(kGateOffDb);
			const int ramp = static_cast<int>(std::lround(clampTo(rampChoice, 0.0f, kRampCount - 1)));

			lag = static_cast<unsigned>(std::lround(clampTo(lagSamples, 1.0f, 64.0f)));
			gate = fromDb(gateLevel) - gateOffset;
			allSpike = gain >= (ramp == kTipsInward ? kSplitEndDb : kAllSpikeDb);
			height.setTarget(spikeHeight(gain, lag));

			for (int i = 0; i < kRampCount; i++)
			{
				const Ramp r = static_cast<Ramp>(i);
				const int source = ramp == kTipsInward && allSpike ? kBigSwingsFirst : ramp;
				threshold[i].setTarget(fromDb(rampThresholdDb(r, gain, gateLevel)) - gateOffset);
				share[i].setTarget(i == source ? 1.0f : 0.0f);
			}
		}

		void jump()
		{
			height.jump();
			for (int i = 0; i < kRampCount; i++)
			{
				threshold[i].jump();
				share[i].jump();
			}
		}

		// Every detector always runs, so that fading to another never starts from an old state.
		float next(float x, float smoothing)
		{
			if (height.moving())
				height.step(smoothing);

			for (int i = 0; i < kRampCount; i++)
			{
				if (threshold[i].moving())
					threshold[i].step(smoothing);
				if (share[i].moving())
					share[i].step(smoothing);
			}

			const float opens = static_cast<float>(heldSign.next(x, threshold[kGateOpens].value, lag));
			const float swings = static_cast<float>(swingGatedSign.next(x, gate, threshold[kBigSwingsFirst].value, allSpike, lag));
			const float tips = splitSign.next(x, threshold[kTipsInward].value, lag);
			return height.value * (share[kGateOpens].value * opens + share[kBigSwingsFirst].value * swings + share[kTipsInward].value * tips);
		}

	private:
		float lastGain = NAN, lastLag = NAN, lastGate = NAN, lastRamp = NAN;
		unsigned lag = 1;
		float gate = 0;
		bool allSpike = false;
		Smoothed height, threshold[kRampCount], share[kRampCount];

		HeldSign heldSign;
		SwingGatedSign swingGatedSign;
		SplitSign splitSign;
	};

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
			spikes = {};
			lowPass = {};
			settled = false;
		}

		void setControls(float gainDb, float lagSamples, float gateDb, float toneHz, float ramp)
		{
			spikes.setControls(gainDb, lagSamples, gateDb, ramp);

			if (toneHz != lastToneHz)
			{
				const float hz = clampTo(toneHz, 500.0f, kToneOpenHz);
				cutoff.setTarget(static_cast<float>(std::tan(M_PI * std::min<double>(hz / rate, 0.49))));
				filtered.setTarget(hz < kToneOpenHz ? 1.0f : 0.0f);
				lastToneHz = toneHz;
			}

			if (!settled)
			{
				spikes.jump();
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
				const float broken = x + spikes.next(x, smoothing);
				const float toned = lowPass.next(broken);
				out[i] = softLimit(broken + filtered.value * (toned - broken));
			}
		}

	private:
		double rate;
		float smoothing;
		bool settled = false;

		Smoothed cutoff, filtered;
		float lastToneHz = NAN;

		DcBlocker dcBlocker;
		Spikes spikes;
		LowPass lowPass;
	};
}
