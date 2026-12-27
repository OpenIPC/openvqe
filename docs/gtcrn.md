# GTCRN on a camera

[GTCRN](https://github.com/Xiaobin-Rong/gtcrn) (Rong et al. 2024) is a neural
noise reducer with 48 K parameters. `engines/gtcrn.py` runs the published
network through ONNX Runtime. `engines/gtcrn_net.h` is the same network written
by hand for a camera's processor, with the same weights and the same scores.

C generated from the network by onnx2c took 96 % of a Hi3516EV300's core. This
takes 9.8 %. What made the difference, on that Cortex-A7:

- **Whole vectors.** Maps are stored band by band with the channels together,
  so a layer adds up columns of its matrix instead of taking dot products.
- **16-bit products.** The chip needs about 2.2 cycles for a multiply and add
  of floats and 0.95 of 16-bit integers, loads included. Matrices are 16-bit
  with a step for each output; a layer's input is scaled by its own largest
  value. Activations and norms stay in floats.
- **No zeros.** The filterbank's matrices are nearly empty: two weights for a
  bin are kept. The first layer and the neighbours it is given are one matrix.
- **Sums in registers.** A compiler wrote sums kept in small arrays back to
  memory at every step; variables with names stay in registers.
- **A short tanh**, good to 0.0014. On `dev` it scored the same as an exact one.

It has 16 kHz only, adds 16 ms of delay, and takes 110 KB of a compressed image.

`engines/gtcrn_weights.h` is made from the published file. To make it again,
with `onnx` installed:

    scripts/gtcrn_weights.py deps/gtcrn/stream/onnx_models/gtcrn_simple.onnx > engines/gtcrn_weights.h
