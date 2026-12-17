"""ci/build_s2.sh: Asterwake's companion reads (dm/host/companion.c guest_read) fall back to the kernel's copy (process_vm_readv of this process: a read of a page that is
not there fails, it does not fault) when the checked guest copy refuses: an Unreal game whose FMallocBinned3 the rewriter cut allocates from the host's heap, outside the
memory the game owns (FINAL FANTASY RESONANCE: "reader: name pool did not validate", the page "Unsupported game version"). Writes stay checked. NX_COMPANION_HOST_READS=0: off.
  patch_companion.py <engine root>"""
import sys
f = f'{sys.argv[1]}/dm/host/companion.c'; s = open(f).read()
if 'pnl_host_read' in s: print('companion.c: host reads already in'); sys.exit(0)
o1 = 'static int guest_read(void *user, uint64_t address, void *out, size_t size) {\n    if (guest_copy(address, out, size, 0)) return 0;\n'
n1 = '''#include <sys/uio.h>
// PNL (peanuts-native-linux ci/aw/patch_companion.py): a read the checked copy refused, through the kernel: memory of this process outside the game's own (the host's heap,
// where an Unreal game allocates once its FMallocBinned3 is cut); a page that is not there fails instead of faulting
static int pnl_host_read(uint64_t address, void *out, size_t size) {
    static int off = -1; if (off < 0) { const char *e = getenv("NX_COMPANION_HOST_READS"); off = e && e[0] == '0'; }
    if (off || !size) return 0;
    struct iovec l = {out, size}, r = {(void *)(uintptr_t)address, size};
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (ssize_t)size;
}
static int guest_read(void *user, uint64_t address, void *out, size_t size) {
    if (guest_copy(address, out, size, 0) && !pnl_host_read(address, out, size)) return 0;
'''
if s.count(o1) != 1: print('[RED] companion.c: guest_read is not the one the patch knows: left as it is'); sys.exit(1)
s = s.replace(o1, n1)
for inc in ('#include <stdlib.h>\n', '#include <unistd.h>\n'):
    if inc not in s: s = inc + s
open(f, 'w').write(s)
print('companion.c: reads outside the game\'s memory through the kernel')
