"""ci/build_s2.sh: Asterwake's vk_android_build.py with worker processes (pnl_vkproc.py, DMSH_VK_PROC_WORKERS=1), and the row of vk_android_same.tsv that keeps its
libraries' version: the change decides nothing in the output (how many processes translate), as that table's rows say of a tools change.
  patch_vkbuild.py <engine root> <ci/aw folder>"""
import hashlib, os, re, shutil, sys
root, here = sys.argv[1], sys.argv[2]
tools = os.path.join(root, 'dm/gfx/tools'); f = os.path.join(tools, 'vk_android_build.py')
sys.path.insert(0, tools)
s = open(f).read()
if 'DMSH_VK_PROC_WORKERS' in s: print('vk_android_build.py: worker processes already in'); sys.exit(0)


def version():   # vk_android_build.py's vk_version, read from the files as they are now
    import dmsh_chain
    gfx = os.path.dirname(tools)
    h = hashlib.sha256(b'dmsh_chain\0' + dmsh_chain.version().encode() + b'\0')
    for x in ['tools/vk_android_build.py', 'tools/vk_android_spv.py', 'tools/vk_android_delta.py', 'nvn/dmsh_abi_vk.h']:
        h.update(x.encode() + b'\0' + open(os.path.join(gfx, x), 'rb').read() + b'\0')
    d = h.hexdigest()[:12]
    for line in open(os.path.join(tools, 'vk_android_same.tsv')):
        if line.startswith('#') or not line.strip(): continue
        c = line.rstrip('\n').split('\t')
        if c[0] == d: return d, c[1]
    return d, d


m = re.search(r'#define DMSH_VK_CHAIN "([0-9a-f]+)"', open(os.path.join(root, 'dm/gfx/nvn/dmsh_chain_vk.h')).read())
_, v0 = version()
if not m or m.group(1) != v0:
    print(f'[RED] vk_android_build.py: the library version {v0} is not the hosts\' ({m and m.group(1)}): left as it is'); sys.exit(1)
ed = [
    ("    from concurrent.interpreters import QueueEmpty\n    _STOP = [False]\n",
     "    if WORKER.get('proc'): from queue import Empty as QueueEmpty   # PNL: a worker process (pnl_vkproc.py)\n    else: from concurrent.interpreters import QueueEmpty\n    _STOP = [False]\n"),
    ("""        try:
            from concurrent import interpreters as ci
            self.gate, self.jobs, self.results, self.stop = (ci.create_queue() for _ in range(4))
            for _ in range(XLATE_J): self.gate.put(1)
            env, argv, path = json.dumps(dict(os.environ)), json.dumps(sys.argv), json.dumps(sys.path)
            for i in range(n):
                it = ci.create(); self.interps.append(it)
                it.prepare_main(argv=argv, path=path, env=env, script=os.path.abspath(__file__), cfg=json.dumps({'id': i, 'w': w, 'threads': t}),
                                gate=self.gate, jobs=self.jobs, results=self.results, stop=self.stop)
                it.exec(WORKER_SETUP)   # one at a time: the environment is the process's
            for it in self.interps:
                th = threading.Thread(target=self.serve, args=(it,)); th.start(); self.threads.append(th)
            ready = 0
""",
     """        self.proc = os.environ.get('DMSH_VK_PROC_WORKERS') == '1'   # PNL: worker processes (pnl_vkproc.py), which may start the translator and spirv-val programs
        try:
            if self.proc: self.start_procs(n, t)
            else:
                from concurrent import interpreters as ci
                self.gate, self.jobs, self.results, self.stop = (ci.create_queue() for _ in range(4))
                for _ in range(XLATE_J): self.gate.put(1)
                env, argv, path = json.dumps(dict(os.environ)), json.dumps(sys.argv), json.dumps(sys.path)
                for i in range(n):
                    it = ci.create(); self.interps.append(it)
                    it.prepare_main(argv=argv, path=path, env=env, script=os.path.abspath(__file__), cfg=json.dumps({'id': i, 'w': w, 'threads': t}),
                                    gate=self.gate, jobs=self.jobs, results=self.results, stop=self.stop)
                    it.exec(WORKER_SETUP)   # one at a time: the environment is the process's
                for it in self.interps:
                    th = threading.Thread(target=self.serve, args=(it,)); th.start(); self.threads.append(th)
            ready = 0
"""),
    ("""    def serve(self, it):
""", """    def start_procs(self, n, t):   # PNL: the workers as spawned processes (pnl_vkproc.run), with multiprocessing's queues
        import multiprocessing as mp, pnl_vkproc
        ctx = mp.get_context('spawn')
        self.gate, self.jobs, self.results, self.stop = (ctx.Queue() for _ in range(4))
        for _ in range(XLATE_J): self.gate.put(1)
        env, argv, path, script = json.dumps(dict(os.environ)), json.dumps(sys.argv), json.dumps(sys.path), os.path.abspath(__file__)
        main = sys.modules['__main__']; mf, ms = main.__dict__.pop('__file__', None), getattr(main, '__spec__', None)
        main.__spec__ = None   # (spawn would run this script again in each child as its __main__)
        try:
            for i in range(n):
                p = ctx.Process(target=pnl_vkproc.run, args=(argv, path, env, script, json.dumps({'id': i, 'w': w, 'threads': t, 'proc': 1}),
                                                            self.gate, self.jobs, self.results, self.stop), daemon=True)
                p.start(); self.interps.append(p)
        finally:
            if mf is not None: main.__file__ = mf
            main.__spec__ = ms
        for p in self.interps:
            th = threading.Thread(target=self.serve_proc, args=(p,)); th.start(); self.threads.append(th)

    def serve_proc(self, p):   # PNL: a worker process ended: as an interpreter whose script ended (WORKER_RUN)
        p.join()
        if p.exitcode: self.results.put(worker_message('fail', -1, f'the worker process ended with {p.exitcode}'))

    def serve(self, it):
"""),
    ("""        from concurrent.interpreters import QueueEmpty
        while True:
            try: return json.loads(self.results.get_nowait())
""", """        if self.proc: from queue import Empty as QueueEmpty   # PNL
        else: from concurrent.interpreters import QueueEmpty
        while True:
            try: return json.loads(self.results.get_nowait())
"""),
    ("""        for it in self.interps:
            try: it.close()
""", """        for it in self.interps:
            if self.proc:   # PNL: a worker process ends after the shader in hand
                it.join(30)
                if it.is_alive(): it.terminate(); it.join(5)
                continue
            try: it.close()
"""),
    ("if PROCS > 1 and not (XLATE_LIB and isinstance(VALIDATE, SpirvValLib)):",
     "if PROCS > 1 and not (XLATE_LIB and isinstance(VALIDATE, SpirvValLib)) and os.environ.get('DMSH_VK_PROC_WORKERS') != '1':   # PNL: processes may start programs"),
]
for o, n_ in ed:
    if s.count(o) != 1: print(f'[RED] vk_android_build.py: {o.splitlines()[0]!r} found {s.count(o)} times: left as it is'); sys.exit(1)
for o, n_ in ed: s = s.replace(o, n_)
open(f, 'w').write(s)
shutil.copy(os.path.join(here, 'pnl_vkproc.py'), os.path.join(tools, 'pnl_vkproc.py'))
d1, v1 = version()
if v1 != v0:
    with open(os.path.join(tools, 'vk_android_same.tsv'), 'a') as t:
        t.write(f'{d1}\t{v0}\tPeanuts Native for Linux: worker processes (DMSH_VK_PROC_WORKERS), the same library\n')
d2, v2 = version()
assert v2 == v0, (v2, v0)
print(f'vk_android_build.py: worker processes in (tools digest {d1}, library version {v0} as before)')
