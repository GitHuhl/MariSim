# Prague Sky Model (vendored)

`PragueSkyModel.h`, `PragueSkyModel.cpp` and `LICENSE.txt` (Apache-2.0) are copied unmodified from
https://github.com/PetrVevoda/pragueskymodel at commit `2385c912e9051c1258013ff8c3ce2e19e10fb917`
(Copyright 2022 Charles University). The model is described in:

- Wilkie et al., *A fitted radiance and attenuation model for realistic atmospheres*, ACM
  Transactions on Graphics (SIGGRAPH 2021), 40(4).
- Vévoda et al., *A Wide Spectral Range Sky Radiance Model*, Computer Graphics Forum 41(7), 2022.

MariSim uses it through `native/src/sky` (spectral evaluation, CIE integration, baking) and the
`PragueSky` Godot class. It is built with C++ exceptions enabled (it throws on dataset errors);
`native/src/sky/sky.cpp` catches them. The CIE table in `native/src/sky/cie.h` is taken from the
same repository's `PragueSkyModelTest.h`.

The coefficient dataset (`PragueSkyModelGround.dat`, 103 MB) is not in git: Nix fetches it from
the authors' link (`nix/project.nix`, `skyDataset`, pinned by SHA-256) and `nix-shell` sets
`MARISIM_SKY_DATASET` to it.
