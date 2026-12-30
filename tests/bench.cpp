// Times the effect in 64-frame blocks at 48 kHz, with its knobs still and moving.
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

#include "flush_denormals.h"
#include "i2s_faultline.h"

int main()
{
	constexpr size_t block = 64, blocks = 48000 * 60 / block;
	std::minstd_rand random(1);
	std::uniform_real_distribution<float> hiss(-0.01f, 0.01f);
	std::vector<float> in(48000 / block * block), out(block);

	for (size_t i = 0; i < in.size(); i++)
		in[i] = 0.3f * std::sin(static_cast<float>(i) * 0.0144f) + hiss(random);

	for (int ramp = 0; ramp < I2sFaultline::kRampCount; ramp++)
		for (bool moving : { false, true })
		{
			I2sFaultline::Processor processor(48000);
			float sum = 0, worst = 0;
			const auto start = std::chrono::steady_clock::now();

			for (size_t i = 0; i < blocks; i++)
			{
				const FlushDenormals flushDenormals;
				const float turn = moving ? static_cast<float>(i % 100) / 100 : 0.2f;
				const auto blockStart = std::chrono::steady_clock::now();
				processor.setControls(turn * 24, 6, -54 - turn, 5000 + 1000 * turn, static_cast<float>(ramp));
				processor.process(&in[i * block % in.size()], out.data(), block);
				worst = std::max(worst, std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - blockStart).count());
				sum += out[0];
			}

			const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / (block * blocks);
			std::printf("ramp %d, knobs %s: %.2f ns per sample, %.4f%% of real time, slowest block %.1f us of 1333 (check %g)\n", ramp, moving ? "moving" : "still ", ns, ns * 48000 / 1e7, worst, static_cast<double>(sum));
		}
}
