import os
import sys

PER_LINE = 32


def main():
    if len(sys.argv) not in (6, 7):
        raise SystemExit("usage: embed_bin.py <input> <output> <header> <namespace> <symbol> [stamp]")
    source, output, header, namespace, symbol = sys.argv[1:6]
    stamp = sys.argv[6] if len(sys.argv) == 7 else None
    with open(source, "rb") as handle:
        data = handle.read()
    lines = [f'#include "{header}"', "", f"namespace {namespace} {{", ""]
    if len(data) == 0:
        lines.append(f"    alignas(4) const unsigned char {symbol}[1] = {{0}};")
    else:
        lines.append(f"    alignas(4) const unsigned char {symbol}[{len(data)}] = {{")
        for start in range(0, len(data), PER_LINE):
            lines.append("        " + ",".join(str(b) for b in data[start:start + PER_LINE]) + ",")
        lines.append("    };")
    lines.append(f"    const unsigned int {symbol}Size = {len(data)};")
    lines.append("}")
    text = "\n".join(lines) + "\n"
    unchanged = False
    if os.path.exists(output):
        with open(output, "r", encoding="utf-8") as handle:
            unchanged = handle.read() == text
    if not unchanged:
        os.makedirs(os.path.dirname(os.path.abspath(output)), exist_ok=True)
        with open(output, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
        print("wrote", output)
    if stamp:
        os.makedirs(os.path.dirname(os.path.abspath(stamp)), exist_ok=True)
        with open(stamp, "w", encoding="utf-8") as handle:
            handle.write("")


if __name__ == "__main__":
    main()
