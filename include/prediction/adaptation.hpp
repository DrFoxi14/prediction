#pragma once

namespace prediction {

struct LayerWeights {
	double micro = 1.0;
	double gravity = 1.0;
	double memory = 1.0;
};

struct EffectiveLayerWeights {
	double micro = 1.0 / 3.0;
	double gravity = 1.0 / 3.0;
	double memory = 1.0 / 3.0;
};

struct LayerSurprise {
	double micro = 0.0;
	double gravity = 0.0;
	double memory = 0.0;
	double aggregate = 0.0;
};

} // namespace prediction
