The decoder of LZ5 2.0 (renamed Lizard), from https://github.com/inikep/lizard at 87e9a2a7126ce0fd7a77be24276accaa43789dad, unchanged: `lib/lizard_decompress.c`, the entropy
decoder it uses and their headers. BSD 2-clause (`LICENSE`); the files in `entropy/` are BSD or GPLv2, at your choice (their headers).

`scripts/patch_upstream.py` (`lz5_worker`) puts it into the builder's Oodle worker (`unoodle`), for games whose files are LZ5-compressed (DRAGON QUEST XI S).
