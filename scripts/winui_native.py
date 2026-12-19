"""Materialize the native WinUI project in a generated Windows source tree."""
import json
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
NAMESPACE = 'http://schemas.microsoft.com/developer/msbuild/2003'
PLATFORMS = {'x86_64-pc-windows-msvc': 'x64', 'aarch64-pc-windows-msvc': 'ARM64'}


def literal(path):
    # XML quoting and MSBuild item/property escaping are separate steps.
    return ''.join(f'%{ord(c):02X}' if c in "%$@();'*?" else c for c in str(path))


def build(source, library, extra, external, triple):
    if triple not in PLATFORMS:
        raise ValueError(f'WinUI requires an x64 or ARM64 MSVC target, got {triple}')
    source = source.resolve()
    output = source / 'build'
    output.mkdir(exist_ok=True)
    template = ROOT / 'backends/windows/Eidos.vcxproj'
    ET.register_namespace('', NAMESPACE)
    tree = ET.parse(template)
    ns = {'': NAMESPACE}
    tree.find('PropertyGroup/EidosExternal', ns).text = str(external).lower()
    includes = [ROOT / 'include']
    metadata = source / 'eidos-build.json'
    if metadata.exists():
        native = json.loads(metadata.read_text(encoding='utf-8')).get('native', {})
        for directory in native.get('sources', []):
            includes.append((source / directory).resolve().relative_to(source))
    paths = tree.find('ItemDefinitionGroup/ClCompile/AdditionalIncludeDirectories', ns)
    paths.text = ';'.join([*map(literal, includes), paths.text])
    libs = tree.find('ItemDefinitionGroup/Link/AdditionalDependencies', ns)
    if library is not None:
        libs.text = literal(library.resolve()) + ';' + libs.text
    group = tree.find('ItemGroup[@Label="NativeSources"]', ns)
    for index, path in enumerate(extra):
        relative = path.resolve().relative_to(source)
        item = ET.SubElement(group, f'{{{NAMESPACE}}}ClCompile', Include=literal(relative))
        ET.SubElement(item, f'{{{NAMESPACE}}}ObjectFileName').text = f'$(IntDir)native-{index}.obj'
    project = source / template.name
    ET.indent(tree)
    tree.write(project, encoding='utf-8', xml_declaration=True)
    subprocess.run(['msbuild', project.name, '/restore', '/t:Build', '/p:Configuration=Release',
                    '/p:Platform=' + PLATFORMS[triple]], cwd=source, check=True)
    return output / ('EidosHost.dll' if external else 'Eidos.exe')
