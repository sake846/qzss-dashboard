"""Generate offline QZQSM fixtures independently of the firmware decoder.

Cabinet Office QZSS, 2027-01-28, tables 2-1 through 2-7:
https://qzss.go.jp/technical/dod/dc-report/isos7j000000nm5h-att/details_202701.pdf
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
    return field(bit, 16, 28 << 11 | (1 + minute // 60) << 6 | minute % 60)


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


def emit_dcx(provider, hazard, severity, instruction, area=0, towns=(), prefectures=(),
             ellipse=None, additional_ellipse=None, duration=0, minute=240,
             onset_week=0, evacuation_direction=0):
    """Reconstruct one unique official MT44 test pattern from the Cabinet Office PDF."""
    preamble = (0x53, 0x9A, 0xC6)[len(dcx_sentences) % 3]
    data = (field(24, 2, 0) | field(26, 9, 111) | field(35, 5, provider) |
            field(40, 7, hazard) | field(47, 2, severity) | field(49, 1, onset_week) |
            field(50, 14, minute) | field(64, 2, duration) | field(66, 1, 1) |
            field(70, 10, instruction))
    if provider in (2, 3):
        if towns:
            data |= field(146, 1, 1)
            for i, code in enumerate(towns[:4]):
                data |= field(147 + i * 16, 16, code)
        else:
            codes = range(1, 48) if area == "all-prefectures" else prefectures
            for code in codes:
                if not 1 <= code <= 47:
                    raise ValueError(f"Invalid prefecture code: {code}")
                data |= field(194-code, 1, 1)
    elif area:
        data |= field(146, 16, area)
    if ellipse:
        latitude, longitude, major, minor, azimuth = ellipse
        lat_code = round((latitude + 90.0) * 65535 / 180.0)
        lon_code = round((longitude + 180.0) * 131071 / 360.0)
        data |= (field(80, 16, lat_code) | field(96, 17, lon_code) |
                 field(113, 5, major) | field(118, 5, minor) | field(123, 6, azimuth))
        data |= field(129, 2, 0)
    if additional_ellipse:
        latitude, longitude, major, minor, azimuth = additional_ellipse
        lat_code = round((latitude + 90.0) * 131071 / 180.0)
        lon_code = round((longitude - 45.0) * 131071 / 180.0)
        data |= (field(162, 1, evacuation_direction) | field(163, 17, lat_code) |
                 field(180, 17, lon_code) | field(197, 5, major) |
                 field(202, 5, minor) | field(207, 7, azimuth))
    frame = field(0, 8, preamble) | field(8, 6, 44) | data | field(214, 6, 1)
    assert frame & 0xFFFFFF == 0
    remainder = frame
    while remainder.bit_length() > 24:
        remainder ^= 0x1864CFB << (remainder.bit_length() - 25)
    body = f"QZQSM,55,{(frame | remainder) << 2:063X}"
    checksum = reduce(xor, body.encode("ascii"))
    dcx_sentences.append("$" + body + f"*{checksum:02X}")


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
pdf = cache / "details_202701.pdf"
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

# Cabinet Office, January 2027 DCX test distribution.
# Include each unique MT44 payload pattern once; identical four-second retransmissions
# are omitted because the live receiver de-duplicates them.
dcx_week_minute = 3*24*60 + 60  # Thursday 01:00 UTC, the second scheduled run.
l_alert_areas = [1101, 13101, 27100, 47201]
l_alert_centres = [
    (43.055, 141.345), (35.694, 139.753),
    (34.693, 135.502), (26.212, 127.681),
]
for scenario_start, hazards in [(dcx_week_minute, range(1, 61)),
                                 (dcx_week_minute+30, range(61, 114))]:
    for index, hazard in enumerate(hazards):
        cycle = index // 15
        area = l_alert_areas[cycle]
        ellipse = None
        if hazard >= 61:
            latitude, longitude = l_alert_centres[cycle]
            ellipse = (latitude, longitude, 19, 18, 0)
        emit_dcx(1, hazard, cycle, 0, area=area, ellipse=ellipse, duration=3,
                 minute=scenario_start + index//2)

# J-Alert: 10 guidance values, 10 prefecture masks, and 4 municipality lists,
# once for FDMA and once for Related Ministries.
prefecture_masks = [
    (1,), (2, 3, 4, 5, 6, 7), (8, 9, 10, 11, 12, 13, 14),
    (15, 16, 17, 18, 19, 20), (21, 22, 23, 24),
    (25, 26, 27, 28, 29, 30), (31, 32, 33, 34, 35),
    (36, 37, 38, 39), (40, 41, 42, 43, 44, 45, 46), (47,),
]
municipality_lists = [(1101,), (1101, 13101), (1101, 13101, 27100),
                      (1101, 13101, 27100, 47201)]
j_alert_guidance = [0, 128, 129, 130, 131, 132, 133, 134, 135, 136]
for provider, scenario_start in [(2, dcx_week_minute+60),
                                  (3, dcx_week_minute+75)]:
    for index, instruction in enumerate(j_alert_guidance):
        if instruction == 0:
            hazard, severity = 95, 3
        elif instruction == 136:
            hazard, severity = 113, 0
        else:
            hazard, severity = 8, 3
        emit_dcx(provider, hazard, severity, instruction, area="all-prefectures",
                 minute=scenario_start + index//2)
    for index, mask in enumerate(prefecture_masks):
        emit_dcx(provider, 113, 0, 136, prefectures=mask,
                 minute=scenario_start + (10+index)//2)
    for index, towns in enumerate(municipality_lists):
        emit_dcx(provider, 113, 0, 136, towns=towns,
                 minute=scenario_start + (20+index)//2)

# Municipality scenarios 3.1 and 3.2: three hazards, ten guidance values,
# four severity/area blocks, and (for 3.1) both additional-area directions.
municipality_areas = [1202, 13201, 27140, 47382]
municipality_centres = [
    (41.768, 140.728), (35.666, 139.316),
    (34.573, 135.483), (24.467, 123.008),
]
municipality_hazards = [68, 74, 82]
municipality_guidance = [0, 1, 126, 257, 258, 515, 516, 773, 774, 775]
for scenario_start, has_additional_area in [
        (dcx_week_minute+90, True), (dcx_week_minute+105, False)]:
    for index in range(24):
        cycle = index // 6
        latitude, longitude = municipality_centres[cycle]
        extra = None
        if has_additional_area:
            extra = (latitude+0.006, longitude+0.006, 6, 5, 0)
        emit_dcx(
            4, municipality_hazards[index % 3], cycle,
            municipality_guidance[index % len(municipality_guidance)],
            area=municipality_areas[cycle],
            ellipse=(latitude, longitude, 12, 10, 0),
            additional_ellipse=extra, duration=3,
            minute=scenario_start + index//2,
            evacuation_direction=index % 2 if has_additional_area else 0)

assert len(dcx_sentences) == 209

header = """// Generated by tools/generate_demo.py. Reconstructed test data, not live reception.
#pragma once
inline constexpr const char *demoSentences[] = {
"""
header += "".join(f'    "{line}\\r\\n",\n' for line in sentences)
header += "};\ninline constexpr const char *demoDcxSentences[] = {\n"
header += "".join(f'    "{line}\\r\\n",\n' for line in dcx_sentences)
Path("src/DemoSentences.h").write_text(header + "};\n", encoding="utf-8")
