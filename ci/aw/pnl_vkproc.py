"""Peanuts Native for Linux (ci/build_s2.sh puts this beside Asterwake's vk_android_build.py): a shader worker as a process of its own.

vk_android_build.py's workers (DMSH_VK_PROCS) are sub-interpreters, which may not start programs; on Linux the translator (the dotnet dmsh_xlate) and spirv-val are
programs, so the build ran on this process's threads, the Python half of each shader holding the GIL: about one core. With DMSH_VK_PROC_WORKERS=1 the Pool starts its
workers as spawned processes (multiprocessing queues in place of the interpreters' queues), each running the script as WORKER_SETUP and WORKER_RUN do."""
import json, os, runpy, sys, traceback


def run(argv, path, env, script, cfg, gate, jobs, results, stop):
    sys.argv, sys.path[:] = json.loads(argv), json.loads(path)
    e = json.loads(env)
    for k in set(os.environ) - set(e): del os.environ[k]
    for k, v in e.items():
        if os.environ.get(k) != v: os.environ[k] = v
    sys.stdout = sys.stderr = open(os.devnull, 'w')   # the parent prints the build's lines once
    try:
        runpy.run_path(script, run_name='__main__', init_globals={'VK_BUILD_WORKER': dict(json.loads(cfg), gate=gate, jobs=jobs, results=results, stop=stop)})
        results.put(json.dumps(['fail', -1, 'the worker ended without serving']))
    except SystemExit as x:
        if x.code not in (0, None): results.put(json.dumps(['fail', -1, f'exit: {x.code}']))
    except BaseException as x:
        results.put(json.dumps(['fail', -1, ''.join(traceback.format_exception(x))[-1500:]]))
