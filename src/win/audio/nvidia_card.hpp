#pragma once

// Whether an NVIDIA graphics card is in this computer: CUDA and TensorRT run Sing's studio model on nothing else.
// Asked of DXGI once per process, as a card is not swapped while Apple Music runs.

namespace ampify::win {

bool HasNvidiaCard();

}  // namespace ampify::win
