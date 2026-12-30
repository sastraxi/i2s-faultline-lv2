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

	// Tips Inward never quite becomes the real fault, so just before its thresholds meet, that takes over.
	constexpr float kSplitEndDb = 5.89f;

	// How the spikes come in. Same values as the TTL.
	enum Ramp
	{
		kSteepestFirst,
		kTopOfThePhrase,
		kLoadedDice,
		kTipsInward,
		kRampCount
	};

	inline float fromDb(float db)
	{
		return std::pow(10.0f, db / 20.0f);
	}

	// Clamps, and turns NaN into lo.
	inline float clampTo(float value, float lo, float hi)
	{
		return value >= lo ? std::min(value, hi) : lo;
	}

	constexpr float kFittedGateDb = -54.0f, kStartDb = -22.4f;

	// The gains the tables below are given at, and straight lines between them.
	constexpr int kKnots = 14;
	constexpr float kKnotGains[kKnots] = { 0, 0.25f, 0.5f, 1, 1.5f, 2, 2.5f, 3, 3.5f, 4, 4.5f, 5, 5.5f, 6 };

	inline float interpolate(const float* values, float gainDb)
	{
		int i = 1;
		while (gainDb > kKnotGains[i])
			i++;

		return values[i - 1] + (values[i] - values[i - 1]) * (gainDb - kKnotGains[i - 1]) / (kKnotGains[i] - kKnotGains[i - 1]);
	}

	// How far from zero Tips Inward puts its spikes, in dBFS, at a gain below kAllSpikeDb.
	// Tuned by ear for a Gate of -54. Neater curves changed which crossings spike.
	inline float tipsThresholdDb(float gainDb, float gateDb)
	{
		constexpr float levels[kKnots] = { -22.4f, -23.9f, -26.1f, -28.8f, -31.0f, -33.1f, -35.0f, -37.0f, -39.1f, -41.4f, -44.2f, -48.1f, -53.0f, -54.0f };

		if (gainDb >= kAllSpikeDb)
			return gateDb;

		return gateDb + (interpolate(levels, gainDb) - kFittedGateDb) / (kStartDb - kFittedGateDb) * (kStartDb - gateDb);
	}

	// The score a crossing has to beat, for the other ramps. Zero lets every crossing through.
	// In dB, matched to the same growth in volume as Tips Inward. The last knot is always zero.
	inline float rampScore(Ramp ramp, float gainDb, float gateDb)
	{
		constexpr float scores[][kKnots - 1] = {
			{ -34.3f, -34.3f, -36.4f, -42.3f, -45.7f, -48.8f, -51.4f, -54.1f, -56.4f, -58.8f, -61.5f, -64.9f, -69.4f },
			{ -11.1f, -11.1f, -12.5f, -13.9f, -15.4f, -16.6f, -18.0f, -19.4f, -20.9f, -22.3f, -24.0f, -26.2f, -29.3f },
			{ -23.7f, -23.7f, -24.6f, -27.5f, -30.5f, -32.7f, -34.8f, -36.7f, -38.7f, -40.9f, -43.3f, -46.2f, -50.1f }
		};
		constexpr float lastGain = kKnotGains[kKnots - 2];

		if (gainDb >= kAllSpikeDb)
			return 0;

		const float* row = scores[ramp];
		const float fitted = interpolate(row, std::min(gainDb, lastGain));
		const float fall = std::min((kAllSpikeDb - gainDb) / (kAllSpikeDb - lastGain), 1.0f);
		return fall * fromDb(row[0] + (fitted - row[0]) * (kStartDb - gateDb) / (kStartDb - kFittedGateDb));
	}

	// Dividing by lag keeps the volume about the same as Lag changes. ALGORITHM.md has the rest.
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

	// What is known about a crossing as it happens.
	struct Crossing
	{
		float peak;    // of the swing before it
		float slope;   // from the sample before it, as if at 48 kHz
		float seconds; // since the last one
	};

	// Decides which crossings spike. Only does any work at a crossing.
	class Picker
	{
	public:
		explicit Picker(double rate) : sampleRate(static_cast<float>(rate)) {}

		void setRamp(Ramp r) { ramp = r; }

		bool pick(float peak, float step, uint32_t samples, float bar)
		{
			const Crossing c = { peak, step * sampleRate / 48000.0f, static_cast<float>(samples) / sampleRate };

			// Kept up whatever the ramp, so that changing it never starts from an old state.
			phrase = std::max(c.peak, phrase * std::exp(c.seconds / -0.25f));

			switch (ramp)
			{
			case kTopOfThePhrase:
				return c.peak / std::sqrt(phrase) > bar;
			case kLoadedDice:
				return c.peak * (0.25f + random()) > bar;
			default:
				return c.slope > bar;
			}
		}

	private:
		// 0 to 1. Always the same run of numbers, so a take renders the same way twice.
		float random()
		{
			seed ^= seed << 13;
			seed ^= seed >> 17;
			seed ^= seed << 5;
			return static_cast<float>(seed >> 8) * 0x1p-24f;
		}

		float sampleRate;
		Ramp ramp = kSteepestFirst;
		float phrase = 1e-4f;
		uint32_t seed = 2463534242u;
	};

	// The real fault, but only the crossings the picker likes count.
	class PickedSign
	{
	public:
		explicit PickedSign(double rate) : picker(rate) {}

		int next(float x, float gate, float bar, bool all, unsigned lag)
		{
			const bool was = negative;
			negative = x < (negative ? gate : -gate);
			const bool crossed = negative != was;
			const float level = std::fabs(x);
			since++;

			bool counts = false;
			if (crossed)
			{
				counts = picker.pick(peak, std::fabs(x - last), since, bar) || all;
				peak = 0;
				since = 0;
			}
			peak = std::max(peak, level);
			last = x;

			falls = (falls << 1) | static_cast<uint64_t>(counts && negative);
			rises = (rises << 1) | static_cast<uint64_t>(counts && was);
			const uint64_t window = ~uint64_t{ 0 } >> (64 - lag);
			return std::popcount(falls & window) - std::popcount(rises & window);
		}

		Picker picker;

	private:
		bool negative = false;
		float peak = 0, last = 0;
		uint32_t since = 0;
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
		explicit Spikes(double rate) : picked(rate) {}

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
			const Ramp ramp = static_cast<Ramp>(std::lround(clampTo(rampChoice, 0.0f, kRampCount - 1)));

			lag = static_cast<unsigned>(std::lround(clampTo(lagSamples, 1.0f, 64.0f)));
			gate = fromDb(gateLevel) - gateOffset;
			allSpike = gain >= (ramp == kTipsInward ? kSplitEndDb : kAllSpikeDb);
			height.setTarget(spikeHeight(gain, lag));

			// Tips Inward has a detector of its own. The rest only differ in which crossings they pick.
			const Detector source = ramp == kTipsInward && !allSpike ? kSplit : kPicked;
			for (int i = 0; i < kDetectorCount; i++)
				share[i].setTarget(i == source ? 1.0f : 0.0f);

			const Ramp picking = ramp == kTipsInward ? kSteepestFirst : ramp;
			picked.picker.setRamp(picking);
			bar[kSplit].setTarget(fromDb(tipsThresholdDb(gain, gateLevel)) - gateOffset);
			bar[kPicked].setTarget(rampScore(picking, gain, gateLevel));

			// Each ramp's bar is on a scale of its own, so there is nothing to glide through.
			if (picking != lastPicking)
				bar[kPicked].jump();
			lastPicking = picking;
		}

		void jump()
		{
			height.jump();
			for (int i = 0; i < kDetectorCount; i++)
			{
				bar[i].jump();
				share[i].jump();
			}
		}

		// Every detector keeps running, so a fade to another never starts from an old state.
		float next(float x, float smoothing)
		{
			if (height.moving())
				height.step(smoothing);

			for (int i = 0; i < kDetectorCount; i++)
			{
				if (bar[i].moving())
					bar[i].step(smoothing);
				if (share[i].moving())
					share[i].step(smoothing);
			}

			const float picks = static_cast<float>(picked.next(x, gate, bar[kPicked].value, allSpike, lag));
			const float tips = splitSign.next(x, bar[kSplit].value, lag);
			return height.value * (share[kPicked].value * picks + share[kSplit].value * tips);
		}

	private:
		enum Detector { kPicked, kSplit, kDetectorCount };

		float lastGain = NAN, lastLag = NAN, lastGate = NAN, lastRamp = NAN;
		Ramp lastPicking = kSteepestFirst;
		unsigned lag = 1;
		float gate = 0;
		bool allSpike = false;
		Smoothed height, bar[kDetectorCount], share[kDetectorCount];

		PickedSign picked;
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
			spikes = Spikes(rate);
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

				// Also catches NaN. Past +60 dBFS the input is broken, not loud.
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
		Spikes spikes{ 48000 };
		LowPass lowPass;
	};
}
