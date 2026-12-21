#!/usr/bin/env python3
"""Build a private Go AES-GCM overlay for one Linux/arm64 binary."""

import argparse
import json
import subprocess
from pathlib import Path


def generate(go, destination):
    root, os, arch = subprocess.check_output(
        [go, "env", "GOROOT", "GOOS", "GOARCH"], text=True
    ).splitlines()
    if (os, arch) != ("linux", "arm64"):
        raise SystemExit("ZX279133 requires a linux/arm64 Go build")
    package = Path(root).resolve() / "src/crypto/internal/fips140/aes/gcm"
    out = destination.resolve()
    out.mkdir(parents=True, exist_ok=True)
    asm = package / "gcm_asm.go"
    text = asm.read_text()
    for original, updated in (
        ("\tproductTable [256]byte\n",
         "\tproductTable [256]byte\n\tzx *zxSession\n"),
        ("func initGCM(g *GCM) {\n\tif !supportsAESGCM {\n\t\treturn",
         "func initGCM(g *GCM) {\n\tif !supportsAESGCM {\n\t\tg.zx = newZXSession(g)\n\t\treturn"),
        ("\t\tsealGeneric(out, g, nonce, plaintext, data)",
         """\t\tif g.zx != nil && g.zx.run(g, out, nonce, plaintext, data, false) == zxOK {
			return
		}
		sealGeneric(out, g, nonce, plaintext, data)"""),
        ("\t\treturn openGeneric(out, g, nonce, ciphertext, data)",
         """\t\tif g.zx != nil {
			switch g.zx.run(g, out, nonce, ciphertext, data, true) {
			case zxOK:
				return nil
			case zxAuthFailed:
				return errOpen
			}
		}
		return openGeneric(out, g, nonce, ciphertext, data)"""),
    ):
        if text.count(original) != 1:
            raise SystemExit("ZX279133 Go overlay requires review for this Go release")
        text = text.replace(original, updated)
    (out / asm.name).write_text(text)
    mapping = {str(asm): str(out / asm.name)}
    for name in ("zx_linux_arm64.go", "zx_linux_arm64_test.go"):
        mapping[str(package / name)] = str(Path(__file__).resolve().with_name(name + ".in"))
    (out / "overlay.json").write_text(json.dumps({"Replace": mapping}, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--go", default="go")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    generate(args.go, args.out)
