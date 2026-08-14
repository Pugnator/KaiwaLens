// Deliberately empty (#366). The ELF constructor/destructor pair that lived
// here printed to stdout, parsed config.yml and configured logging on load,
// and wrote metrics.txt on unload — side effects no embedding host can opt
// out of, and the mirror of the DllMain problem on Windows. That work now
// lives in kaiwaCoreInit() / kaiwaCoreShutdown() (kaiwa_runtime.hpp), called
// explicitly by each shell.
