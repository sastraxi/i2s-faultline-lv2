#include <new>

#include <lv2/core/lv2.h>

#include "flush_denormals.h"
#include "i2s_faultline.h"

namespace {
	// Same order as the TTL.
	enum Port : uint32_t { kInput, kOutput, kGain, kLag, kGate, kTone, kRamp, kPortCount };

	struct Plugin
	{
		explicit Plugin(double rate) : processor(rate) {}

		I2sFaultline::Processor processor;
		void* ports[kPortCount] = {};

		float control(Port port) const { return *static_cast<const float*>(ports[port]); }
	};

	LV2_Handle instantiate(const LV2_Descriptor*, double rate, const char*, const LV2_Feature* const*)
	{
		return new (std::nothrow) Plugin(rate);
	}

	void connectPort(LV2_Handle instance, uint32_t port, void* data)
	{
		if (port < kPortCount)
			static_cast<Plugin*>(instance)->ports[port] = data;
	}

	void activate(LV2_Handle instance)
	{
		static_cast<Plugin*>(instance)->processor.reset();
	}

	void run(LV2_Handle instance, uint32_t frames)
	{
		const FlushDenormals flushDenormals;
		auto& plugin = *static_cast<Plugin*>(instance);

		plugin.processor.setControls(plugin.control(kGain), plugin.control(kLag), plugin.control(kGate), plugin.control(kTone), plugin.control(kRamp));
		plugin.processor.process(static_cast<const float*>(plugin.ports[kInput]), static_cast<float*>(plugin.ports[kOutput]), frames);
	}

	void cleanup(LV2_Handle instance)
	{
		delete static_cast<Plugin*>(instance);
	}

	const LV2_Descriptor descriptor = { PLUGIN_URI, instantiate, connectPort, activate, run, nullptr, cleanup, nullptr };
}

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index)
{
	return index == 0 ? &descriptor : nullptr;
}
