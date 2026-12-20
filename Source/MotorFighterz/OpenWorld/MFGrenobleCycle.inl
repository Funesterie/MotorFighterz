#pragma once

// Simplified local solar arc: 06:00 east at the horizon, noon south at 49 degrees, 18:00 west.
// A single world clock drives the fog, solar light, moon, post process and city lamp pool.
namespace MFGrenobleCycle
{
	inline float WrapHour(double Hour)
	{
		const double Wrapped = FMath::Fmod(Hour, 24.0);
		const double Positive = Wrapped < 0.0 ? Wrapped + 24.0 : Wrapped;
		return Positive >= 24.0 ? 0.f : static_cast<float>(Positive);
	}
	struct FLight
	{
		float Elevation;
		float Bearing;
		float Day;
		float Twilight;
		float Lamps;
	};

	inline FLight Sample(float Hour)
	{
		const float Phase = (Hour - 6.f) / 24.f;
		const float Elevation = 49.f * FMath::Sin(2.f * UE_PI * Phase);
		const float Day = FMath::SmoothStep(-8.f, 12.f, Elevation);
		const float Twilight = 1.f - FMath::SmoothStep(0.0f, 19.f, FMath::Abs(Elevation));
		// The lamp lenses switch just after sunset; the 96 real spotlights fade in/out with civil twilight.
		const float Lamps = 1.f - FMath::SmoothStep(-6.f, -0.5f, Elevation);
		return { Elevation, 90.f + 360.f * Phase, Day, Twilight, Lamps };
	}
}
