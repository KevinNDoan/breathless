#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
test_dir=$(mktemp -d "$PWD/target/publish-test.XXXXXX")
trap 'rm -rf "$test_dir"' EXIT
xcrun --sdk macosx clang -mmacosx-version-min=13.0 -fobjc-arc -Wall -Wextra -Werror -Inative \
    -framework AppKit -framework QuartzCore -framework PDFKit -framework ImageIO -framework UniformTypeIdentifiers -lz \
    native/editor.m native/equation.m native/format.m native/texcompiler.m \
    native/glass.m native/dialogs.m native/binder.m tests/publish.m -o "$test_dir/check"
"$test_dir/check" "$test_dir"
python3 - "$test_dir" <<'PY'
from pathlib import Path
import sys, zipfile, xml.etree.ElementTree as ET
p = Path(sys.argv[1])
with zipfile.ZipFile(p/'book.epub') as z:
    assert z.testzip() is None
    mime = z.infolist()[0]
    assert mime.filename == 'mimetype' and not mime.extra and mime.compress_type == zipfile.ZIP_STORED
    assert z.read(mime) == b'application/epub+zip'
    for item in z.namelist()[1:]:
        ET.fromstring(z.read(item))
        assert b'NEVER_PUBLIC' not in z.read(item)
    opf = ET.fromstring(z.read('book.opf'))
    files = {x.get('id'): x.get('href') for x in opf.find('{*}manifest')}
    assert all(x in z.namelist() for x in files.values())
    assert [files[x.get('idref')] for x in opf.find('{*}spine')] == ['part1.xhtml','part2.xhtml','part3.xhtml']
    assert b'First &lt;scene&gt;' in z.read('navigation.xhtml') and b'Source &amp; detail.' in z.read('part2.xhtml')
with zipfile.ZipFile(p/'credits.epub') as z:
    metadata = ET.fromstring(z.read('book.opf')).find('{*}metadata')
    assert metadata.find('{*}creator').text == 'A & B'
    assert metadata.find('{*}publisher').text == 'Book <House>'
    assert metadata.find('{*}identifier').text == 'urn:isbn:1234'
    assert metadata.find('{*}language').text == 'fr-CA'
    assert z.read('cover.png').startswith(b'\x89PNG')
    assert len(ET.fromstring(z.read('navigation.xhtml')).findall('.//{*}ol/{*}li/{*}ol/{*}li')) == 2
with zipfile.ZipFile(p/'illustrated.epub') as z:
    assert z.read('image1.png').startswith(b'\x89PNG') and b'image1.png' in z.read('part1.xhtml')
script = ET.parse(p/'book.fdx')
assert script.getroot().tag == 'FinalDraft'
assert script.find('.//ScriptNote/Paragraph/Text').text == 'Source & detail.'
assert {'Dialogue','Character','Scene Heading','Parenthetical'} <= {x.get('Type') for x in script.findall('./Content/Paragraph')}
assert r'\$20 \& is 50\% off' in (p/'book.tex').read_text()
print('EPUB packaging and navigation, Final Draft XML, and LaTeX escapes passed.')
PY
