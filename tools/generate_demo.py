"""Generate offline QZQSM fixtures independently of the firmware decoder.

Cabinet Office QZSS, 2026-12-24, tables 2-1 through 2-7:
https://qzss.go.jp/technical/dod/dc-report/isos7j000000nm5h-att/details_202612_r1.1.pdf
Cabinet Office DCX, January 2027 test distribution:
https://qzss.go.jp/technical/dod/dc-report/rnhmsi0000003kh5-att/dcx_test_data_details_202701.pdf
Synthetic transport fields: SV 55, rotating preamble and Vn 1.
"""
from functools import reduce
from hashlib import sha256
from operator import xor
from pathlib import Path
import sys
from urllib.request import urlretrieve

cache = Path(".pio")
cache.mkdir(exist_ok=True)
sys.path.insert(0, str(cache / "pdf_lib"))
from pypdf import PdfReader

sentences = []
dcx_sentences = []


def field(bit, width, value):
    """Zero-based MSB position in the 250-bit L1S frame."""
    assert 0 <= value < 1 << width
    return value << (250 - bit - width)


def event(bit, minute):
    return field(bit, 16, 24 << 11 | (1 + minute // 60) << 6 | minute % 60)


def emit(hazard, minute, data):
    preamble = (0x53, 0x9A, 0xC6)[len(sentences) % 3]
    frame = (field(0, 8, preamble) | field(8, 6, 43) | field(14, 3, 7) |
             field(17, 4, hazard) | field(21, 4, 12) | event(25, minute) |
             data | field(214, 6, 1))
    # Polynomial division over the data followed by 24 zero bits.
    assert frame & 0xFFFFFF == 0
    remainder = frame
    while remainder.bit_length() > 24:
        remainder ^= 0x1864CFB << (remainder.bit_length() - 25)
    body = f"QZQSM,55,{(frame | remainder) << 2:063X}"
    checksum = reduce(xor, body.encode("ascii"))
    sentences.append(f"${body}*{checksum:02X}")


def emit_dcx(provider, hazard, severity, instruction, area=0, towns=(), ellipse=None,
             additional_ellipse=None, duration=0, minute=240):
    """Reconstruct official MT44 test cases described in the Cabinet Office PDF."""
    preamble = (0x53, 0x9A, 0xC6)[len(dcx_sentences) % 3]
    data = (field(24, 2, 0) | field(26, 9, 111) | field(35, 5, provider) |
            field(40, 7, hazard) | field(47, 2, severity) | field(50, 14, minute) |
            field(64, 2, duration) | field(66, 1, 1) | field(70, 10, instruction))
    if provider == 2:
        if towns:
            data |= field(146, 1, 1)
            for i, code in enumerate(towns[:4]):
                data |= field(147 + i * 16, 16, code)
        elif area == "all-prefectures":
            for bit in range(147, 194):
                data |= field(bit, 1, 1)
    elif area:
        data |= field(146, 16, area)
    if ellipse:
        latitude, longitude, major, minor, azimuth = ellipse
        lat_code = round((latitude + 90.0) * 65535 / 180.0)
        lon_code = round((longitude + 180.0) * 131071 / 360.0)
        data |= (field(80, 16, lat_code) | field(96, 17, lon_code) |
                 field(113, 5, major) | field(118, 5, minor) | field(123, 6, azimuth))
        # Specific-setting mode 0 with no additional precision bits.
        data |= field(129, 2, 0)
    if additional_ellipse:
        latitude, longitude, major, minor, azimuth = additional_ellipse
        lat_code = round((latitude + 90.0) * 131071 / 180.0)
        lon_code = round((longitude - 45.0) * 131071 / 180.0)
        data |= (field(162, 1, 1) | field(163, 17, lat_code) | field(180, 17, lon_code) |
                 field(197, 5, major) | field(202, 5, minor) | field(207, 7, azimuth))
    frame = field(0, 8, preamble) | field(8, 6, 44) | data | field(214, 6, 1)
    assert frame & 0xFFFFFF == 0
    remainder = frame
    while remainder.bit_length() > 24:
        remainder ^= 0x1864CFB << (remainder.bit_length() - 25)
    body = f"QZQSM,55,{(frame | remainder) << 2:063X}"
    checksum = reduce(xor, body.encode("ascii"))
    dcx_sentences.append(f"${body}*{checksum:02X}")


# Hyuga-nada earthquake, epicenter and observed intensities.
regions = [37, 38, 39, 40, *range(42, 52), 66, 67, 68]
emit(1, 0, field(47, 3, 3) | field(50, 3, 3) | field(53, 9, 201) | event(80, 0) |
     field(96, 9, 10) | field(105, 7, 72) | field(112, 10, 791) |
     field(122, 4, 8) | field(126, 4, 11) | sum(field(129+i, 1, 1) for i in regions))
emit(2, 5, field(53, 9, 226) | event(80, 5) | field(96, 9, 40) | field(105, 7, 64) |
     field(112, 10, 791) | field(123, 7, 32) | field(130, 6, 42) |
     field(143, 8, 132) | field(151, 6, 6))
observed = [(4, 44), (4, 45), (3, 39), (3, 43), (2, 35), (2, 38), (2, 40), (2, 41), (2, 46)]
emit(3, 5, event(53, 5) | sum(field(69+i*9, 9, level << 6 | pref)
                             for i, (level, pref) in enumerate(observed)))

# Tsunami warning, expansion and cancellation.
for minute in (15, 25, 35):
    codes = [600, 610, 760] if minute == 15 else [600, 610, 751, 760]
    data = field(53, 9, 103) if minute == 35 else field(53, 9, 122) | field(62, 9, 123) | field(71, 9, 124)
    data |= field(80, 4, 2 if minute == 35 else 3)
    for i, code in enumerate(codes):
        data |= field(84+i*26, 26, (64+minute) << 14 | 3 << 10 | code)
    emit(5, minute, data)

# Table 2-3-1, Te column. Strip only the PDF layout whitespace.
pdf = cache / "details_202612_r1.1.pdf"
if not pdf.exists():
    urlretrieve("https://qzss.go.jp/technical/dod/dc-report/isos7j000000nm5h-att/" + pdf.name, pdf)
table = PdfReader(pdf).pages[16].extract_text()
cell = table.split("テキスト情報", 1)[1].split("【備考】", 1)[0]
text = "".join(cell.split()).encode("utf-8")
if sha256(text).hexdigest() != "448a5ff30e48a61b87a5efd2a279e6c0d6b73466945676a8541d25fa7c1e87f1":
    raise ValueError("Unexpected Nankai Te payload in table 2-3-1")
pages = [text[i:i+18].ljust(18, b"\0") for i in range(0, len(text), 18)]
for page in reversed(range(len(pages))):
    emit(4, 45, field(53, 4, 5) | field(57, 144, int.from_bytes(pages[page], "big")) |
         field(201, 6, page+1) | field(207, 6, len(pages)))

# Aso eruption and ash forecasts.
cities = [4321400, 4342800, 4343300]
emit(8, 70, event(53, 70) | field(69, 7, 52) | field(76, 12, 503) |
     sum(field(88+i*23, 23, code) for i, code in enumerate(cities)))
for kind, minute, total in [(1, 70, 3), (2, 80, 18)]:
    for first in range(0, total, 4):
        data = event(53, minute) | field(69, 2, kind) | field(71, 12, 503)
        for i in range(first, min(first+4, total)):
            level = 2 if kind == 2 and i < 2 else 1
            data |= field(83+(i-first)*29, 29, (1+i//3) << 26 | level << 23 | cities[i%3])
        emit(9, minute, data)

# Kanto weather warnings and Kinugawa flood warning/clear.
for first in range(0, 14, 6):
    data = field(53, 3, 1)
    for i in range(first, min(first+6, 14)):
        data |= field(56+(i-first)*24, 24, (2 if i < 7 else 23) << 19 | (8+i%7)*10000)
    emit(10, 95, data)
for minute, level in [(95, 2), (110, 1)]:
    emit(11, minute, field(53, 4, level) | field(57, 40, 830303020300))

# Cabinet Office, January 2027 DCX test distribution: representative MT44
# cases from L-Alert, J-Alert, and municipality scenarios (A1 = Test).
emit_dcx(1, 60, 3, 0, area=13101, duration=3)  # Telephone line outage, Chiyoda Ward.
emit_dcx(2, 113, 0, 136, towns=(1101, 13101, 27100, 47201))  # J-Alert test.
emit_dcx(4, 74, 3, 126, area=13201, ellipse=(35.66, 139.32, 9, 7, 8),
         additional_ellipse=(35.67, 139.31, 6, 5, 30), duration=3)  # Hachioji rainfall.

header = """// Generated by tools/generate_demo.py. Reconstructed test data, not live reception.
#pragma once
inline constexpr const char *demoSentences[] = {
"""
header += "".join(f'    "{line}\\r\\n",\n' for line in sentences)
header += "};\ninline constexpr const char *demoDcxSentences[] = {\n"
header += "".join(f'    "{line}\\r\\n",\n' for line in dcx_sentences)
Path("src/DemoSentences.h").write_text(header + "};\n", encoding="utf-8")
