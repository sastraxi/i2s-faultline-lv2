#pragma once

#include <cstdint>

#if defined(__SSE__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

// Treats denormals as zero while it is in scope.
class FlushDenormals
{
#if defined(__aarch64__)
public:
	FlushDenormals()
	{
		__asm__ __volatile__("mrs %0, fpcr" : "=r"(saved));
		set(saved | (1u << 24));
	}
	~FlushDenormals() { set(saved); }

private:
	static void set(uint64_t value) { __asm__ __volatile__("msr fpcr, %0" : : "r"(value)); }
	uint64_t saved;
#elif defined(__SSE__) || defined(_M_X64)
public:
	FlushDenormals() : saved(_mm_getcsr()) { _mm_setcsr(saved | 0x8040); }
	~FlushDenormals() { _mm_setcsr(saved); }

private:
	unsigned saved;
#else
public:
	FlushDenormals() {}
	~FlushDenormals() {}
#endif

public:
	FlushDenormals(const FlushDenormals&) = delete;
	FlushDenormals& operator=(const FlushDenormals&) = delete;
};
