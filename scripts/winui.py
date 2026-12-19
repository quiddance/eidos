"""Cross-build a generated WinUI project with a local ARM64 MSVC SDK and C++/WinRT projections."""
import os
from pathlib import Path
import subprocess


class Arm64:
    def __init__(self):
        self.llvm = Path(os.environ['EIDOS_LLVM_BIN'])
        sdk = Path(os.environ['EIDOS_MSVC_ROOT'])
        self.providers = Path(os.environ['EIDOS_WINUI_PROVIDERS'])
        self.vc = sdk / 'VC/Tools/MSVC/14.52.37025'
        self.kit = sdk / 'Windows Kits/10'
        self.version = '10.0.28000.0'
        self.components = [self.providers / 'nuget' / ('microsoft.windowsappsdk.' + name) / '2.6.5'
                           for name in ('winui', 'foundation', 'interactiveexperiences', 'runtime', 'dwrite')]
        self.libdirs = [self.vc / 'lib/arm64'] + [
            self.kit / 'lib' / self.version / sub / 'arm64' for sub in ('ucrt', 'um')]

    def compile(self, path, obj, includes, defines=()):
        system = [self.vc / 'include'] + [
            self.kit / 'include' / self.version / sub for sub in ('ucrt', 'um', 'shared', 'winrt', 'cppwinrt')]
        headers = [*includes, self.providers / 'generated', *(p / 'include' for p in self.components)]
        subprocess.run([self.llvm / 'clang-cl', '--target=aarch64-pc-windows-msvc', '/c', '/utf-8',
                        '/std:c++20', '/bigobj', '/EHsc', '/MD', '/O2', '/DUNICODE', '/D_UNICODE',
                        '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN', '/D_ARM64_WINAPI_PARTITION_DESKTOP_SDK_AVAILABLE=1',
                        *('/D' + d for d in defines), *('/I' + str(p) for p in headers),
                        *(arg for p in system for arg in ('/imsvc', p)), '/Fo' + str(obj), '--', path], check=True)

    def link(self, output, inputs, console=False):
        flags = ['/NOLOGO', '/MACHINE:ARM64', '/OUT:' + str(output), '/OPT:REF', '/OPT:ICF',
                 *('/LIBPATH:' + str(p) for p in self.libdirs)]
        direct = self.providers / 'direct'
        if output.suffix.lower() == '.dll':
            flags.extend(['/DLL', '/IMPLIB:' + str(output.with_suffix('.lib'))])
        else:
            flags.extend(['/SUBSYSTEM:' + ('CONSOLE' if console else 'WINDOWS'), '/MANIFEST:EMBED',
                          "/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'",
                          '/MANIFESTINPUT:' + str(direct / 'APP.MANIFEST'),
                          direct / 'UNDOCKEDREGFREEWINRT-AUTOINITIALIZER.OBJ',
                          direct / 'WINDOWSAPPRUNTIMEAUTOINITIALIZER.OBJ'])
            if not console:
                manifest = Path(__file__).resolve().parents[1] / 'backends/windows/eidos.manifest'
                flags.append('/MANIFESTINPUT:' + str(manifest))
        libs = ('windowsapp runtimeobject kernel32 user32 gdi32 gdiplus windowscodecs '
                'comdlg32 advapi32 shell32 ole32 oleaut32 uuid shcore userenv ws2_32 ntdll '
                'bcrypt synchronization urlmon').split()
        subprocess.run([self.llvm / 'lld-link', *flags, *inputs, *(lib + '.lib' for lib in libs),
                        self.components[1] / 'lib/native/arm64/Microsoft.WindowsAppRuntime.lib',
                        self.components[2] / 'lib/native/arm64/Microsoft.UI.Dispatching.lib'], check=True)

    def rust_env(self):
        return dict(os.environ, CARGO_TARGET_AARCH64_PC_WINDOWS_MSVC_LINKER=str(self.llvm / 'lld-link'),
                    LIB=';'.join(map(str, self.libdirs)))
