#!/usr/bin/env python3
"""Writes kernel/roots.h: the authorities whose word RYGAN takes for who a website is. Browsers trust the same ones.
Run it once in a while, after an update of Ubuntu's ca-certificates, because that list changes a bit every year:
    python3 roots.py /usr/share/ca-certificates/mozilla/*.crt > kernel/roots.h"""
import base64, sys

CURVES = {"2a8648ce3d030107": 23, "2b81040022": 24, "2b81040023": 25}


def read(data, at=0):
    """One value of a certificate: where it starts, where its content starts and where that ends."""
    size, start = data[at + 1], at + 2
    if size & 0x80:
        count = size & 0x7f
        size, start = int.from_bytes(data[start:start + count], "big"), start + count
    return at, start, start + size


def parts(data):
    at, found = 0, []
    while at < len(data):
        first, start, at = read(data, at)
        found.append((data[first:at], data[start:at]))
    return found


def array(name, data):
    print(f"static const unsigned char {name}[] = {{")
    line = "   "
    for byte in data:
        if len(line) > 122:
            print(line)
            line = "   "
        line += f" {byte},"
    print(line + "\n};")


print("// Made by roots.py, from the certificates that come with Ubuntu. Don't change it by hand.")
anchors = []
for number, name in enumerate(sorted(sys.argv[1:])):
    pem = open(name).read().split("-----BEGIN CERTIFICATE-----")[1].split("-----END")[0]
    facts = parts(parts(base64.b64decode(pem))[0][1])[0][1]
    fields = parts(facts)
    fields = fields[1:] if fields[0][0][0] == 0xa0 else fields  # the version may be missing
    subject, (kind, key) = fields[4][0], parts(fields[5][1])
    key = key[1][1:]  # the first byte says how many bits at the end don't count, which is always 0
    array(f"name_{number}", subject)
    kind = [value.hex() for _, value in parts(kind[1])]
    if kind[0] == "2a864886f70d010101":
        n, e = (value.lstrip(b"\0") for _, value in parts(parts(key)[0][1]))
        array(f"n_{number}", n)
        array(f"e_{number}", e)
        key = (f"BR_KEYTYPE_RSA, {{ .rsa = {{ (unsigned char *)n_{number}, sizeof n_{number}, "
               f"(unsigned char *)e_{number}, sizeof e_{number} }} }}")
    else:
        array(f"q_{number}", key)
        key = f"BR_KEYTYPE_EC, {{ .ec = {{ {CURVES[kind[1]]}, (unsigned char *)q_{number}, sizeof q_{number} }} }}"
    anchors.append(f"    {{ {{ (unsigned char *)name_{number}, sizeof name_{number} }}, BR_X509_TA_CA,\n      {{ {key} }} }},")
print("static const br_x509_trust_anchor roots[] = {", *anchors, "};", sep="\n")
