"""Check ONNX conversion and optionally update the selected firmware project."""
import argparse
from collections import Counter
import hashlib
import json
from math import prod
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

try:
    import numpy as np
    import onnx
except ImportError:
    sys.exit("缺少 ONNX 模块。请在配置的 Python 环境中安装 onnx。")

from check_model import generated_memory, tensor_shape

CARD_SHA = "3649d165610479fc46edfa564f5642b241c11e71854e3bdc6b8a0335ca80ea8d"
BENCHMARK_FLOAT = "3ce25b725c8b22a809d334643f0b4f692c391f6cb86be81afa23276a14ccc47b"
BENCHMARK_UINT8 = "7b6192d3a260f5319d37023422d95854eda52a8be41d47c328f6fd5bd48430c2"
ENTRY = re.compile(
    r"\bvoid\s+entry\s*\(\s*const\s+(uint8_t|float)\s+"
    r"(?:(__vccm)\s+)?\*\s*\w+\s*,\s*float\s+__vccm\s*\*\s*\w+\s*\)\s*\{")
TP = onnx.TensorProto


def read_ppu_ram(linker):
    text = linker.read_text(encoding="utf-8-sig")
    ram = {}
    for region in ("LMU9.CACHED", "LMU9.UNCACHED", "CSM", "VCCM"):
        match = re.search(rf"(?m)^[ \t]*{re.escape(region)}[ \t]*:[ \t]*ORIGIN[ \t]*=[^,\n]+,"
                          r"[ \t]*LENGTH[ \t]*=[ \t]*(0[xX][\da-fA-F]+|\d+)[ \t]*([KkMm]?)[ \t]*(?=#|$)", text)
        if not match:
            raise ValueError(f"无法读取 {linker.name} 中 {region} 的容量。")
        size, unit = match.groups()
        ram[region] = int(size, 0) * {"": 1, "K": 1024, "M": 1024**2}[unit.upper()]
    stack = re.search(r"(?m)^[ \t]*LCF_STACKSIZE[ \t]*=[ \t]*(0[xX][\da-fA-F]+|\d+)[ \t]*;", text)
    if not stack:
        raise ValueError(f"无法读取 {linker.name} 中的 PPU 栈预留。")
    ram["stack"] = int(stack[1], 0)
    return ram


def inspect(path, ram):
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    model = onnx.load(path, load_external_data=False)
    if any(t.data_location == TP.EXTERNAL for t in onnx.external_data_helper._get_all_tensors(model)):
        raise ValueError("请选择权重已内嵌的单文件 ONNX。")
    onnx.checker.check_model(model)
    if len(model.graph.input) != 1 or len(model.graph.output) != 1:
        raise ValueError("要求单图像输入、单张量输出。")
    source, target = model.graph.input[0], model.graph.output[0]
    shape, output = tensor_shape(source), tensor_shape(target)
    if len(shape) != 4 or shape[:2] != (1, 3):
        raise ValueError("要求固定尺寸的 [1,3,H,W] RGB 输入。")
    _, _, height, width = shape
    dtype = source.type.tensor_type.elem_type
    input_quantization = None
    if dtype == TP.UINT8:
        readers = [n for n in model.graph.node if source.name in n.input]
        parameters = {t.name: t for t in model.graph.initializer}
        if len(readers) != 1 or readers[0].op_type != "DequantizeLinear" or len(readers[0].input) < 3:
            raise ValueError("UINT8 输入需要由 DequantizeLinear 按 1/255、零点 0 读取。")
        scale, zero = (parameters.get(k) for k in readers[0].input[1:3])
        if scale is None or zero is None:
            raise ValueError("输入量化参数必须是常量。")
        scale, zero = map(onnx.numpy_helper.to_array, (scale, zero))
        if scale.dtype != np.float32 or scale.size != 1 or zero.dtype != np.uint8 or zero.size != 1:
            raise ValueError("UINT8 图像只支持每张量一个 Float32 比例和 UINT8 零点。")
        scale, zero = float(scale.item()), int(zero.item())
        if not np.isfinite(scale) or scale <= 0:
            raise ValueError(f"输入量化比例无效：{scale}。")
        input_quantization = {"scale": scale, "zero_point": zero,
                              "preprocessing": "centered_rgb" if digest == BENCHMARK_UINT8 else "rgb_0_to_1"}
    elif dtype != TP.FLOAT:
        raise ValueError("图像输入须为 UINT8 或 Float32 RGB，Float32 使用 RGB/255。")
    if target.type.tensor_type.elem_type != TP.FLOAT:
        raise ValueError("模型输出必须为 Float32。")
    shared_budget = ram["LMU9.UNCACHED"]
    # Reserve space for the IPC header and the linker's alignment/uncached data.
    shared_required = width * height * 6 + 1024
    if shared_required > shared_budget:
        raise ValueError(f"两帧 RGB 输入及协议预留需要 {shared_required / 1024:.1f} KiB，"
                         f"当前 LMU9 非缓存共享区为 {shared_budget / 1024:.1f} KiB。")
    rows = 0
    if digest in (BENCHMARK_UINT8, BENCHMARK_FLOAT) and output == (1, 16, 7, 7):
        task, classes = "benchmark", 0
    elif len(output) == 2 and output[0] == 1 and 2 <= output[1] <= 255:
        task, classes = "classification", 6 if digest == CARD_SHA else output[1]
    elif len(output) == 3 and output[0] == 1 and output[2] == 6 and output[1] <= 1024:
        task, classes, rows = "detection", 255, output[1]
    elif len(output) == 3 and output[0] == 1 and 5 <= output[1] <= 259:
        task, classes, rows = "yolov8", output[1] - 4, output[2]
    else:
        raise ValueError(f"无法识别输出 {output}。支持分类 [1,C]、检测 [1,N,6] 和 YOLOv8 [1,4+C,N]。")
    if prod(output) * 4 > (ram["VCCM"] - ram["stack"]):
        raise ValueError("输出缓冲本身已超过 PPU 可用向量内存。")
    return dict(task=task, input=shape, input_type="float" if dtype == TP.FLOAT else "uint8_t",
                output=output, classes=classes, rows=rows, sha256=digest, input_quantization=input_quantization,
                operators=dict(Counter((n.domain + "::" if n.domain else "") + n.op_type for n in model.graph.node)),
                shared_images_bytes=width * height * 6)


def fix_card_input(code):
    # This exact reference graph's first convolution uses scalar pixel loads.
    # Keep its large input in shared RAM, as in the shipped firmware.
    substitutions = [
        ("const uint8_t  __vccm  *tensor_input", "const uint8_t *tensor_input"),
        ("const uint8_t  __vccm  *x, const int8_t  __vccm  *w",
         "const uint8_t *x, const int8_t  __vccm  *w"),
        ("const uint8_t __vccm  (*x_)[1][3][96][96]", "const uint8_t (*x_)[1][3][96][96]"),
        ("const uint8_t __vccm (*)[1][3][96][96]", "const uint8_t (*)[1][3][96][96]"),
        ("(const uint8_t  __vccm  *) tensor_input", "tensor_input"),
    ]
    if all(code.count(old) == 1 for old, _ in substitutions):
        for old, new in substitutions:
            code = code.replace(old, new)
    return code



def mark_specialized_template_variables(code):
    # This ONNX2C 1.0.7 kernel specializes those values into literals.
    declarations = (
        (r"\tconst uint32_t O = \d+;", "O"),
        (r"\tfloat x_scale_ = x_scale;;", "x_scale_"),
        (r"\tfloat y_scale_ = y_scale;;", "y_scale_"),
        (r"\tu?int8_t x_zero_point_ = x_zero_point;;", "x_zero_point_"),
        (r"\tfloat __vccm  \(\*y_\)  = \(float __vccm \(\*\)\) y;;", "y_"),
    )
    for declaration, name in declarations:
        code = re.sub(rf"(?m)^{declaration}$", lambda m: f"{m[0]}\n\t(void){name};", code)
    return code

def prepare(path, spec, config, converter, work, ram):
    generated = work / "candidate-model.c"
    layouts = (104,) if spec["sha256"] == BENCHMARK_UINT8 else (105, 104)
    for layout in layouts:
        command = [str(converter), "-punionize", "--arcppu256", f"--memconfig={layout}",
                   "-rconversion-report.txt", path.name]
        with generated.open("wb") as f:
            run = subprocess.run(command, cwd=work, stdout=f, stderr=subprocess.PIPE, timeout=300)
        if run.returncode:
            detail = run.stderr.decode("utf-8", errors="replace").strip()
            if "Cannot fit to memory" in detail:
                raise ValueError(f"模型 {spec['input']} → {spec['output']} 超过 PPU 内存预算。\n{detail}")
            raise ValueError(f"ONNX2C 转换失败（{run.returncode}）。\n{detail}")
        memory = generated_memory(generated)
        code = generated.read_text(encoding="utf-8-sig")
        if spec["sha256"] == CARD_SHA:
            code = fix_card_input(code)
        signature = ENTRY.search(code)
        if not signature or signature[1] != spec["input_type"] or "ONNX2C_INLINE_ARCPPU256" not in code:
            raise ValueError("生成代码与本工程 PPU256 入口不兼容。需要两个参数的 entry，输出为 VCCM Float32。")
        extra_vccm = prod(spec["output"]) * 4
        if signature[2]:
            extra_vccm += prod(spec["input"]) * (4 if spec["input_type"] == "float" else 1)
        vccm = next((region for region in memory if region["name"] == "VCCM"), None)
        csm = next((region for region in memory if region["name"] == "CSM_RW"), None)
        if (vccm and vccm["used"] + extra_vccm <= ram["VCCM"] - ram["stack"]
                and (not csm or csm["used"] <= ram["CSM"])):
            break
        if layout == 105:
            print("默认内存布局超出工程 RAM 预算，改用 ONNX2C 布局 104 重试。")
    else:
        raise ValueError("加入固件缓冲和栈后超出工程 PPU RAM 预算。")
    code = mark_specialized_template_variables(code)
    _, _, height, width = spec["input"]
    identifier = hashlib.sha256(json.dumps(spec, sort_keys=True).encode()).hexdigest()[:8]
    values = dict(PPU_MODEL_INPUT_WIDTH=f"{width}U", PPU_MODEL_INPUT_HEIGHT=f"{height}U",
                  PPU_MODEL_OUTPUT_CHANNELS=f"{prod(spec['output'])}U",
                  PPU_CARD_CLASS_COUNT=f"{spec['classes']}U", PPU_MODEL_DETECTION_ROWS=f"{spec['rows']}U",
                  PPU_MODEL_CONTRACT=f"0x{identifier}U")
    values["PPU_MODEL_TASK"] = {
        "classification": "PPU_TASK_CLASSIFICATION", "benchmark": "PPU_TASK_BENCHMARK",
    }.get(spec["task"], "PPU_TASK_DETECTION")
    if spec["task"] == "benchmark" and "#define PPU_TASK_BENCHMARK" not in config:
        raise ValueError("当前工程版本缺少 PPU 性能测试适配，请先更新工程。")
    for name, value in values.items():
        pattern = rf"(?m)^#define[ \t]+{name}[ \t]+[^\n]+$"
        replacement = value if name == "PPU_MODEL_TASK" else f"({value})"
        config, count = re.subn(pattern, f"#define {name} {replacement}", config)
        if count != 1:
            raise ValueError(f"工程缺少可部署配置项 {name}。")
    flags = {"PPU_MODEL_SCORE_THRESHOLD": "(0.25F)"}
    if spec["input_type"] == "float":
        flags["PPU_MODEL_INPUT_FLOAT"] = ""
    if spec["task"] == "yolov8":
        flags["PPU_MODEL_YOLOV8_RAW"] = ""
    if signature[2]:
        flags["PPU_MODEL_INPUT_VCCM"] = ""
    quantization = spec["input_quantization"]
    if quantization and quantization["preprocessing"] == "rgb_0_to_1":
        pixels = np.arange(256, dtype=np.float64)
        mapped = np.clip(np.rint(pixels / (255.0 * quantization["scale"])) +
                         quantization["zero_point"], 0, 255).astype(np.uint8)
        if not np.array_equal(mapped, pixels):
            flags["PPU_MODEL_INPUT_LUT"] = "{" + ",".join(map(str, mapped)) + "}"
    config = re.sub(r"(?m)^#define[ \t]+PPU_MODEL_(?:SCORE_THRESHOLD|INPUT_FLOAT|YOLOV8_RAW|INPUT_VCCM|INPUT_LUT)\b[^\n]*\n",
                    "", config)
    block = "".join(f"#define {name} {value}\n" if value else f"#define {name}\n"
                    for name, value in flags.items())
    config = config.replace("#define PPU_MODEL_CONFIG_H\n", "#define PPU_MODEL_CONFIG_H\n" + block, 1)
    spec.update(memory=memory, firmware_buffer_vccm_bytes=extra_vccm, converter_memory_layout=layout)
    return code, config



VECTOR_CALC = {
    "abs", "add", "and", "avg", "cmac", "cmp", "convert", "div", "fadd", "fabs",
    "fcmp", "fcvt", "fdiv", "fma", "fmadd", "fmax", "fmin", "fmsub", "fmul",
    "fsub", "mac", "max", "min", "mpy", "mul", "neg", "or", "rsqrt", "shl",
    "shr", "sqrt", "sub", "widenb", "xor",
}


def assembly_functions(assembly):
    bodies = {}
    symbol = None
    for line in assembly.splitlines():
        label = re.match(r"^(entry|node_\w+):", line)
        if label:
            symbol = label[1]
            bodies[symbol] = []
        elif line.startswith(".Lfunc_end"):
            symbol = None
        elif symbol is not None:
            bodies[symbol].append(line)
    return {symbol: "\n".join(body) for symbol, body in bodies.items()}


def vector_evidence(body):
    counts = Counter(re.findall(r"(?m)^[ \t]+(vv[a-z][a-z0-9.]*)\s+%vr\d+\b", body))
    op = lambda mnemonic: mnemonic[2:].split(".", 1)[0]
    calc = sorted(i for i in counts if op(i) in VECTOR_CALC)
    memory = sorted(i for i in counts if op(i) in ("ld", "st"))
    other = sorted(set(counts) - set(calc) - set(memory))
    return calc, memory, other



def inline_instructions(assembly, entry, code, source_name):
    """Attribute inlined entry instructions only when LLVM names a node line."""
    source_ids = set(re.findall(
        rf'(?m)^\s*\.file\s+(\d+)\s+(?:".*?"\s+)?"{re.escape(source_name)}"(?:\s|$)',
        assembly,
    ))
    line_nodes = {}
    node = None
    for number, line in enumerate(code.splitlines(), 1):
        start = re.match(r"^\s*(?:FUNC_PREFIX\s+)?void\s+(node_\w+)\s*\(", line)
        if start:
            node = start[1]
        if node:
            line_nodes[number] = node
        if line.startswith("}"):
            node = None
    by_node = {}
    node = None
    for line in entry.splitlines():
        loc = re.match(r"^\s*\.loc\s+(\d+)\s+(\d+)", line)
        if loc:
            node = line_nodes.get(int(loc[2])) if loc[1] in source_ids else None
        if node:
            by_node.setdefault(node, []).append(line)
    return {node: "\n".join(lines) for node, lines in by_node.items()}

def show_simd_report(code, acs, include_dir, work, flash=None):
    compiler = Path(acs) / "arc-llvm/bin/clang.exe"
    if not acs or not compiler.is_file():
        if flash is not None:
            raise ValueError("请先在上方选择含 PPU ARC LLVM 工具链的 ACS 目录，再检查 Flash 容量。")
        print("SIMD：未检查。请选择包含 PPU ARC LLVM 编译器的 ACS eclipse 目录后再试。")
        return
    candidate = work / "model-for-simd.c"
    assembly = work / "model-ppu.s"
    candidate.write_text(code, encoding="utf-8")
    run = subprocess.run(
        [str(compiler.resolve()), "-march=av2hs", "-mcpu=tc4d", "-O2", "-g",
         "-fshort-enums", "-DIFX_ILLD_PPU_USAGE", "-I", str(include_dir),
         "-S", str(candidate), "-o", str(assembly)],
        cwd=work, capture_output=True, timeout=120,
    )
    if run.returncode:
        diagnostic = run.stderr.decode("utf-8", errors="replace").strip()
        raise ValueError(f"模型试转通过，但 PPU 汇编生成失败。\n{diagnostic}")
    assembly_text = assembly.read_text(encoding="utf-8-sig")
    functions = assembly_functions(assembly_text)
    if "entry" not in functions:
        raise ValueError("生成了 PPU 汇编，但未找到模型入口，无法核实 SIMD。")
    entry = functions["entry"]
    inline = inline_instructions(assembly_text, entry, code, candidate.name)
    calls = set(re.findall(r"(?m)^\s*(?:bl|b|jl)(?:\.[a-z0-9]+)*\s+(node_\w+)", entry))
    nodes = re.findall(r"/\*\s*Node Nr\s+(\d+)\s*\*/\s*(node_\w+)\s*\(", code)
    report_text = (work / "conversion-report.txt").read_text(encoding="utf-8-sig")
    active = report_text.partition("## Active Nodes")[2].split("\n## ", 1)[0]
    names = {}
    for row in active.splitlines():
        columns = [column.strip() for column in row.strip().strip("|").split("|")]
        if len(columns) >= 2 and columns[0].isdigit():
            names[columns[0]] = columns[1] + " " + columns[-1]
    entry_calc, entry_memory, _ = vector_evidence(entry)
    calc_count = 0
    lines = ["SIMD 检查（ACS ARC PPU，-O2，模型汇编）"]
    for number, symbol in nodes:
        title = names.get(number, symbol)
        called = symbol in calls
        inlined = not called and symbol in inline
        if symbol not in functions and not inlined:
            lines.append(f"  节点 {number} {title}：独立函数未保留，无法单独确认。")
            continue
        calc, memory, other = vector_evidence(inline[symbol] if inlined else functions[symbol])
        if calc:
            evidence = "有向量计算：" + ", ".join(calc)
        elif memory:
            evidence = "有向量访存，未见已识别的向量算术：" + ", ".join(memory)
        elif other:
            evidence = "有向量指令，未确认向量算术：" + ", ".join(other)
        else:
            evidence = "未见向量指令"
        if (called or inlined) and calc:
            calc_count += 1
        if inlined:
            evidence += "（入口内联代码，按源位置归属）"
        elif not called:
            evidence += "（独立函数体；入口未能归属）"
        lines.append(f"  节点 {number} {title}：{evidence}。")
    prefix = "SIMD："
    if calc_count or entry_calc:
        prefix += f"已确认有向量计算。已归属到算子的节点 {calc_count} 个。"
    else:
        prefix += "在入口和可归属的调用中未确认向量计算。"
    lines.insert(1, prefix)
    lines.append("  入口向量算术：" + (", ".join(entry_calc) if entry_calc else "未见") + "。")
    if entry_memory:
        lines.append("  入口向量访存：" + ", ".join(entry_memory) + "。")
    if not nodes:
        lines.append("  未找到可映射的转换节点。")
    lines.append("静态结果用于确认生成的指令，耗时和加速倍数需另行实测。")
    report = work / "simd-report.txt"
    report.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines))
    print(f"SIMD 汇编：{assembly}\nSIMD 报告：{report}")
    if flash is not None:
        check_flash(compiler.resolve(), include_dir / "ppu.lsl", assembly, work, *flash)


def check_flash(compiler, linker, assembly, work, origin, capacity):
    """Link only the candidate and ARC startup using the project's Flash layout."""
    def run(tool, *args):
        return subprocess.run([str(tool), *map(str, args)], cwd=work, capture_output=True,
                              encoding="utf-8", errors="replace", timeout=120)

    def kib(size):
        return f"{size / 1024:,.1f} KiB"

    limit = origin + capacity
    print(f"PPU Flash 分区（ppu.lsl）：0x{origin:08X}–0x{limit - 1:08X}，{kib(capacity)}。")
    target = ("-march=av2hs", "-mcpu=tc4d")
    obj = work / "model-ppu.o"
    assembled = run(compiler, *target, "-c", assembly, "-o", obj)
    if assembled.returncode:
        raise ValueError(f"PPU 模型目标文件生成失败。\n{assembled.stderr.strip()}")

    # Retain the model entry during section GC, along with the startup code.
    probe = work / "model-probe.c"
    probe.write_text("int main(void) { return 0; }\n", encoding="ascii")
    elf = work / "model-probe.elf"
    linked = run(compiler, *target, "-O2", "-lcrt0", "-lnsim", "-T", linker,
                 "-Wl,--gc-sections,-u,entry", probe, obj, "-o", elf)
    if linked.returncode:
        endings = re.findall(
            r"\(ending at (0x[0-9a-fA-F]+)\) will not fit in region "
            r"'PFLASH\d+\.PPU' that ends at (0x[0-9a-fA-F]+)", linked.stderr)
        excess = max((int(end, 16) - limit for end, bound in endings if int(bound, 16) == limit),
                     default=0)
        if excess > 0:
            raise ValueError(f"PPU Flash 容量不足。模型试链接需要 {kib(capacity + excess)}，"
                             f"比分区多 {kib(excess)}。\n{linked.stderr.strip()}")
        raise ValueError(f"PPU 模型试链接失败。\n{linked.stderr.strip()}")

    segments = run(compiler.with_name("llvm-objdump.exe"), "-p", elf)
    if segments.returncode:
        raise ValueError(f"无法读取 PPU 试链接的 Flash 占用。\n{segments.stderr.strip()}")
    loads = re.findall(r"(?m)^\s*LOAD[^\r\n]*\bpaddr (0x[0-9a-fA-F]+)[^\r\n]*\n"
                       r"\s*filesz 0x[0-9a-fA-F]+ memsz (0x[0-9a-fA-F]+)", segments.stdout)
    # Include all linker reservations at Flash load addresses, including alignment gaps.
    ends = []
    for address, length in loads:
        start, size = int(address, 16), int(length, 16)
        if origin <= start < limit and size:
            ends.append(start + size)
    if not ends:
        raise ValueError("试链接产物没有落在所选 PPU Flash 分区内，无法验证容量。")
    used = max(ends) - origin
    if used > capacity:
        raise ValueError(f"PPU Flash 容量不足。模型试链接需要 {kib(used)}，"
                         f"比分区多 {kib(used - capacity)}。")
    print(f"PPU Flash 检查通过。模型试链接占用 {kib(used)}，剩余 {kib(capacity - used)}"
          "（还需容纳工程的其余 PPU 固件）。")

def update_files(model, config, previous, contents, work):
    pending = []
    committed = 0
    try:
        for target, old, new in zip((model, config), previous, contents):
            if target.read_bytes() != old:
                raise ValueError(f"转换期间工程文件发生变化：{target}")
            (work / (target.name + ".backup")).write_bytes(old)
            with tempfile.NamedTemporaryFile(dir=target.parent, prefix=".onnx2c-", delete=False) as file:
                pending.append(Path(file.name))
                file.write(new.encode("utf-8"))
        for source, target in zip(pending, (model, config)):
            source.replace(target)
            committed += 1
    except OSError:
        if committed:
            rollback = work / (model.name + ".backup")
            with tempfile.NamedTemporaryFile(dir=model.parent, prefix=".onnx2c-", delete=False) as file:
                restore = Path(file.name)
                pending.append(restore)
                file.write(rollback.read_bytes())
            restore.replace(model)
        raise
    finally:
        for source in pending:
            source.unlink(missing_ok=True)


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    p = argparse.ArgumentParser()
    p.add_argument("--onnx", type=Path, required=True)
    p.add_argument("--model-c", type=Path, required=True)
    p.add_argument("--config", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    p.add_argument("--converter", type=Path, required=True)
    p.add_argument("--deploy", action="store_true")
    p.add_argument("--acs", default=None)
    p.add_argument("--ppu-flash-origin", type=lambda value: int(value, 0))
    p.add_argument("--ppu-flash-bytes", type=int)
    args = p.parse_args()
    flash = None
    if args.ppu_flash_origin is not None or args.ppu_flash_bytes is not None:
        if (args.acs is None or args.deploy or args.ppu_flash_origin is None or
                args.ppu_flash_bytes is None or args.ppu_flash_bytes <= 0):
            p.error("Flash checking requires --acs, --ppu-flash-origin and --ppu-flash-bytes.")
        flash = args.ppu_flash_origin, args.ppu_flash_bytes
    work = args.work.resolve(strict=True)
    path = work / "input.onnx"
    shutil.copyfile(args.onnx.resolve(strict=True), path)
    model = args.model_c.resolve(strict=True)
    config = args.config.resolve(strict=True)
    previous = model.read_bytes(), config.read_bytes()
    linker = model.with_name("ppu.lsl")
    ram = read_ppu_ram(linker)
    budget = "，".join(f"{name} {size / 1024:g} KiB" for name, size in ram.items() if name != "stack")
    print(f"工程 PPU RAM（{linker.name}）：{budget}（VCCM 含 {ram['stack'] / 1024:g} KiB 栈）。")
    spec = inspect(path, ram)
    contents = prepare(path, spec, previous[1].decode("utf-8-sig").replace("\r\n", "\n"),
                       args.converter.resolve(strict=True), work, ram)
    if "#define PPU_MODEL_INPUT_LUT " in contents[1]:
        adapter = config.with_name("ppu_interface.c")
        if not adapter.is_file() or "PPU_MODEL_INPUT_LUT" not in adapter.read_text(encoding="utf-8-sig"):
            raise ValueError("此模型需要量化输入映射，请先更新主控 PPU 调用库。")
    if args.deploy:
        update_files(model, config, previous, contents, work)
    print(json.dumps(spec, ensure_ascii=False, indent=2))
    if not args.deploy and args.acs is not None:
        show_simd_report(contents[0], args.acs, model.parent, work, flash)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, RuntimeError, subprocess.SubprocessError, onnx.checker.ValidationError) as error:
        sys.exit(str(error))
