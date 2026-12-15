import sys
import os
from PIL import Image

def next_pow2(x):
    return 1 if x == 0 else 2**(x - 1).bit_length()

if len(sys.argv) != 4:
    print("Uso: python3 png2psp.py <input.png> <output.cpp> <nome_var>")
    sys.exit(1)

in_path, out_cpp, var_name = sys.argv[1], sys.argv[2], sys.argv[3]
out_h = os.path.splitext(out_cpp)[0] + ".h"

img = Image.open(in_path).convert("RGBA")
orig_w, orig_h = img.size

# A GPU do PSP exige dimensões em potência de 2 (ex: 64, 128, 256, 512)
tex_w = max(16, next_pow2(orig_w))
tex_h = max(16, next_pow2(orig_h))

if (orig_w, orig_h) != (tex_w, tex_h):
    canvas = Image.new("RGBA", (tex_w, tex_h), (0, 0, 0, 0))
    canvas.paste(img, (0, 0))
    img = canvas

pixels = list(img.getdata())

# Gera o arquivo header (.h)
with open(out_h, "w") as f:
    f.write(f"#pragma once\n\n")
    f.write(f"const int {var_name}_width = {orig_w};\n")
    f.write(f"const int {var_name}_height = {orig_h};\n")
    f.write(f"const int {var_name}_tex_width = {tex_w};\n")
    f.write(f"const int {var_name}_tex_height = {tex_h};\n")
    f.write(f"extern const unsigned int __attribute__((aligned(16))) {var_name}_pixels[];\n")

# Gera o arquivo fonte (.cpp) com os pixels em formato 0xAABBGGRR (GU_PSM_8888)
with open(out_cpp, "w") as f:
    f.write(f'#include "{os.path.basename(out_h)}"\n\n')
    f.write(f"const unsigned int __attribute__((aligned(16))) {var_name}_pixels[{tex_w * tex_h}] = {{\n")
    for i, (r, g, b, a) in enumerate(pixels):
        val = (a << 24) | (b << 16) | (g << 8) | r
        f.write(f"0x{val:08x},")
        if (i + 1) % 16 == 0:
            f.write("\n")
    f.write("\n};\n")
