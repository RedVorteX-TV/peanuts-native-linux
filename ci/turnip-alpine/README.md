# Alpine's Turnip patches

The Mesa patches of [Alpine](https://github.com/AlpineBuilds/alpine-releases) (`ci/patches` of its source, release 2.0.631), its
Turnip build for the AYN Thor Max (Adreno 740), applied by `ci/build_turnip.sh` to the Mesa commit they are made for (01638af585)
and built for Linux (the msm kernel driver, where Alpine builds for Android's KGSL). The launcher offers the result as the
"Alpine" graphics driver (Settings › Graphics driver). Alpine's own notes on each patch: `ALPINE-README.md`. MIT (`LICENSE`).

Left out: Alpine's pinned build id (`build-id.txt`), which keeps an Android app's shader cache across driver builds.
