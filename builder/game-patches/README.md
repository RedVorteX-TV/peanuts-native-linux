Game patches for experimental (Try it anyway) profiles: `<title ID>/patches.py` (MATCH_CUTS the rewrite takes), put into the profile by `pnl_tool.py new-profile`.
`<title ID>/patches.tsv` holds them as data rows. Shipped now: Metroid Prime 4: Beyond 1.1.0 (3decker-NX e27a1263, from igawa6/peanuts-native pull request 1959 by beep124214eaw,
GPL-3.0-or-later): no crash when the GPU falls more than three frames behind.
Xenoverse 2's full-rate patch (seedds/nxnative) was taken out: with it, models burst as soon as Conton City loaded, which stayed at 30 fps.
A patches.py an earlier release put into a profile is taken out again by new-profile.
