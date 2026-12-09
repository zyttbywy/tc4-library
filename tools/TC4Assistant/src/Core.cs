using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using System.Xml;

namespace TC4Assistant
{
    public enum DownloadPart { Main, Ppu, Both }

    public sealed class AddressRange
    {
        public uint Start, End;
        public bool Restricted;
        public AddressRange(uint start, uint end) { Start = start; End = end; }
        public bool Contains(uint address) { return address >= Start && address < End; }
        public override string ToString() { return String.Format("0x{0:X8} – 0x{1:X8}", Start, End - 1); }
    }

    public sealed class HexImage
    {
        public readonly SortedDictionary<uint, byte> Bytes = new SortedDictionary<uint, byte>();
        public static HexImage Read(string path)
        {
            if (new FileInfo(path).Length > 64L * 1024 * 1024) throw new InvalidDataException("HEX 文件过大。");
            HexImage image = new HexImage();
            ulong baseAddress = 0;
            bool eof = false;
            int number = 0;
            foreach (string raw in File.ReadLines(path))
            {
                ++number;
                string line = raw.Trim();
                if (line.Length == 0) continue;
                try
                {
                    if (eof) throw new InvalidDataException("EOF 后仍有记录");
                    if (line[0] != ':' || line.Length < 11 || (line.Length & 1) == 0)
                        throw new InvalidDataException("记录格式无效");
                    byte[] b = new byte[(line.Length - 1) / 2];
                    for (int i = 0; i < b.Length; ++i) b[i] = Byte.Parse(line.Substring(i * 2 + 1, 2), NumberStyles.HexNumber);
                    if (b.Length != b[0] + 5 || (b.Sum(x => (int)x) & 255) != 0)
                        throw new InvalidDataException("记录长度或校验和错误");
                    int count = b[0], offset = (b[1] << 8) | b[2], type = b[3];
                    if (type == 0)
                    {
                        if ((ulong)offset + (ulong)count > 65536 || baseAddress + (ulong)offset + (ulong)count > 0x100000000UL)
                            throw new InvalidDataException("地址溢出");
                        for (int i = 0; i < count; ++i)
                        {
                            uint address = (uint)(baseAddress + (ulong)offset + (ulong)i);
                            byte existing;
                            if (image.Bytes.TryGetValue(address, out existing) && existing != b[4 + i])
                                throw new InvalidDataException("重叠地址的数据冲突");
                            image.Bytes[address] = b[4 + i];
                        }
                    }
                    else if (type == 1 && count == 0 && offset == 0) eof = true;
                    else if ((type == 2 || type == 4) && count == 2 && offset == 0)
                        baseAddress = (ulong)((b[4] << 8) | b[5]) << (type == 2 ? 4 : 16);
                    else if ((type == 3 || type == 5) && count == 4 && offset == 0) { /* Entry records do not program Flash. */ }
                    else throw new InvalidDataException("不支持或无效的记录类型");
                    if (image.Bytes.Count > 24 * 1024 * 1024) throw new InvalidDataException("镜像超过支持的大小");
                }
                catch (Exception ex) { throw new InvalidDataException("HEX 第 " + number + " 行：" + ex.Message, ex); }
            }
            if (!eof || image.Bytes.Count == 0) throw new InvalidDataException("HEX 缺少 EOF 或没有数据。");
            return image;
        }

        public static string Record(int type, int offset, byte[] data)
        {
            int sum = data.Length + (offset >> 8) + (offset & 255) + type;
            StringBuilder s = new StringBuilder(String.Format(":{0:X2}{1:X4}{2:X2}", data.Length, offset, type));
            foreach (byte b in data) { sum += b; s.Append(b.ToString("X2")); }
            s.Append(((-sum) & 255).ToString("X2"));
            return s.ToString();
        }

        public void Write(string path)
        {
            using (StreamWriter writer = new StreamWriter(path, false, Encoding.ASCII))
            {
                uint? high = null;
                KeyValuePair<uint, byte>[] data = Bytes.ToArray();
                for (int i = 0; i < data.Length; )
                {
                    uint start = data[i].Key, upper = start >> 16;
                    if (high != upper)
                    {
                        writer.WriteLine(Record(4, 0, new byte[] { (byte)(upper >> 8), (byte)upper }));
                        high = upper;
                    }
                    List<byte> chunk = new List<byte>();
                    do { chunk.Add(data[i++].Value); }
                    while (i < data.Length && chunk.Count < 16 && data[i].Key == (ulong)start + (ulong)chunk.Count && (data[i].Key >> 16) == upper);
                    writer.WriteLine(Record(0, (int)(start & 65535), chunk.ToArray()));
                }
                writer.WriteLine(Record(1, 0, new byte[0]));
            }
        }
    }

    public sealed class ProjectInfo
    {
        public string Root, MainDirectory, PpuDirectory, MainFirmware, PpuFirmware;
        public AddressRange PpuFlash;
        public uint PpuFlashOrigin;
        public static ProjectInfo Find(string selected)
        {
            string path = Path.GetFullPath(File.Exists(selected) ? Path.GetDirectoryName(selected) : selected);
            if (!Directory.Exists(path)) throw new DirectoryNotFoundException("工程目录不存在。");
            string root = path;
            if (File.Exists(Path.Combine(path, ".cproject"))) root = Directory.GetParent(path).FullName;
            string[] projects = Directory.GetDirectories(root).Where(p => File.Exists(Path.Combine(p, ".cproject"))).ToArray();
            string[] mains = projects.Where(p => File.ReadAllText(Path.Combine(p, ".cproject")).Contains("tricore.gcc")).ToArray();
            string[] ppus = projects.Where(p => File.ReadAllText(Path.Combine(p, ".cproject")).Contains("toolchain.ppu.arc")).ToArray();
            if (mains.Length == 0 || ppus.Length == 0) throw new InvalidDataException("请选择同时包含 TC4 主控和 PPU 工程的工作区，或其中一个工程目录。");
            if (mains.Length != 1 || ppus.Length != 1) throw new InvalidDataException("目录包含多组主控或 PPU 工程；请使用只包含所需一组双工程的目录，避免选错固件。");
            string main = mains[0], ppu = ppus[0];
            string linker = Path.Combine(ppu, "ppu.lsl");
            if (!File.Exists(linker)) throw new InvalidDataException("未找到 PPU 的 ppu.lsl，无法确认独立分区。");
            string script = Regex.Replace(File.ReadAllText(linker), @"/\*.*?\*/|#[^\r\n]*|//[^\r\n]*", "", RegexOptions.Singleline);
            Match m = Regex.Match(script, @"PFLASH\d+\.PPU\s*:\s*ORIGIN\s*=\s*(0x[0-9a-fA-F]+)\s*,\s*LENGTH\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*([KkMm]?)\b(?!\s*[+*/-])");
            if (!m.Success) throw new InvalidDataException("无法解析 PPU Flash 分区；仅支持 ppu.lsl 中明确的 PFLASHn.PPU 常量布局。");
            ulong start = ParseNumber(m.Groups[1].Value), length = ParseNumber(m.Groups[2].Value);
            if (m.Groups[3].Value.Equals("K", StringComparison.OrdinalIgnoreCase)) length *= 1024;
            if (m.Groups[3].Value.Equals("M", StringComparison.OrdinalIgnoreCase)) length *= 1024 * 1024;
            if (length == 0 || start + length > UInt32.MaxValue) throw new InvalidDataException("PPU 分区范围无效。");
            ProjectInfo info = new ProjectInfo { Root = root, MainDirectory = main, PpuDirectory = ppu,
                PpuFlashOrigin = (uint)start,
                PpuFlash = new AddressRange(FlashLayout.Normalize((uint)start), FlashLayout.Normalize((uint)(start + length))) };
            bool mainReservesPpu = false;
            foreach (string mainLinker in Directory.GetFiles(main, "*.lsl"))
            {
                string mainScript = Regex.Replace(File.ReadAllText(mainLinker), @"/\*.*?\*/|//[^\r\n]*", "", RegexOptions.Singleline);
                Match reservation = Regex.Match(mainScript, @"pfls\d+_ppu\s*\([^)]*\)\s*:\s*org\s*=\s*(0x[0-9a-fA-F]+)\s*,\s*len\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*([KkMm]?)\b(?!\s*[+*/-])", RegexOptions.IgnoreCase);
                if (!reservation.Success || !Regex.IsMatch(mainScript, @"\.ppu_code\)[^\r\n]*\(NOLOAD\)", RegexOptions.IgnoreCase)) continue;
                ulong reservedStart = ParseNumber(reservation.Groups[1].Value), reservedLength = ParseNumber(reservation.Groups[2].Value);
                if (reservation.Groups[3].Value.Equals("K", StringComparison.OrdinalIgnoreCase)) reservedLength *= 1024;
                if (reservation.Groups[3].Value.Equals("M", StringComparison.OrdinalIgnoreCase)) reservedLength *= 1024 * 1024;
                if (reservedStart + reservedLength <= UInt32.MaxValue && FlashLayout.Normalize((uint)reservedStart) == info.PpuFlash.Start && FlashLayout.Normalize((uint)(reservedStart + reservedLength)) == info.PpuFlash.End)
                    mainReservesPpu = true;
            }
            if (!mainReservesPpu) throw new InvalidDataException("主控链接脚本未保留与 PPU 一致的 NOLOAD Flash 分区，无法安全分开下载。");
            info.MainFirmware = FindFirmware(main);
            info.PpuFirmware = FindFirmware(ppu);
            return info;
        }
        static ulong ParseNumber(string s) { return s.StartsWith("0x") ? UInt64.Parse(s.Substring(2), NumberStyles.HexNumber) : UInt64.Parse(s); }
        static string FindFirmware(string project)
        {
            string debug = Path.Combine(project, "Debug"), name = Path.GetFileName(project);
            foreach (string ext in new string[] { ".hex", ".elf" })
                if (File.Exists(Path.Combine(debug, name + ext))) return Path.Combine(debug, name + ext);
            if (Directory.Exists(debug))
                return Directory.GetFiles(debug, "*.hex").Concat(Directory.GetFiles(debug, "*.elf")).FirstOrDefault() ?? "";
            return "";
        }
    }

    public sealed class FlashLayout
    {
        public readonly List<AddressRange> Sectors = new List<AddressRange>();
        public static uint Normalize(uint address)
        {
            return address >= 0x80000000U && address < 0x84100000U ? address + 0x20000000U : address;
        }
        public static FlashLayout Load(string acs)
        {
            string config = Path.Combine(Toolchain.FindFlasherDirectory(acs), "DeviceConfigs", "TC4Dx_A_step.json");
            Dictionary<string, object> root = (Dictionary<string, object>)new JavaScriptSerializer().DeserializeObject(File.ReadAllText(config));
            FlashLayout result = new FlashLayout();
            foreach (Dictionary<string, object> memory in (object[])root["memory"])
            {
                if ((string)memory["memoryName"] != "ProgramFlash") continue;
                foreach (Dictionary<string, object> sector in (object[])memory["physicalSectors"])
                {
                    uint start = Convert.ToUInt32(((string)sector["sectorStartAddress"]).Substring(2), 16);
                    uint end = Convert.ToUInt32(((string)sector["sectorEndAddress"]).Substring(2), 16);
                    result.Sectors.Add(new AddressRange(start, checked(end + 1)) { Restricted = sector.ContainsKey("restricted") && (bool)sector["restricted"] });
                }
            }
            if (result.Sectors.Count == 0) throw new InvalidDataException("烧录器没有提供 TC4Dx Flash 扇区表。");
            return result;
        }
        public AddressRange Sector(uint address) { return Sectors.FirstOrDefault(s => s.Contains(address)); }
        public void ValidatePartition(AddressRange ppu)
        {
            if (ppu.Start >= ppu.End) throw new InvalidDataException("PPU 分区为空。");
            uint cursor = ppu.Start;
            foreach (AddressRange sector in Sectors.OrderBy(s => s.Start))
            {
                if (sector.End <= ppu.Start || sector.Start >= ppu.End) continue;
                if (sector.Start != cursor || sector.End > ppu.End || sector.Restricted)
                    throw new InvalidDataException("PPU 分区没有独占完整的可写擦除扇区，禁止分开下载。");
                cursor = sector.End;
            }
            if (cursor != ppu.End) throw new InvalidDataException("PPU 分区超出设备 Flash 布局。");
        }
    }

    public sealed class PreparedImage
    {
        public readonly HexImage Image = new HexImage();
        public readonly SortedSet<uint> EraseSectors = new SortedSet<uint>();
        public int SkippedConfig, SkippedOther;
        public string Path, Sha256;
        public static PreparedImage Prepare(HexImage main, HexImage ppu, DownloadPart part, AddressRange partition, FlashLayout layout)
        {
            layout.ValidatePartition(partition);
            PreparedImage result = new PreparedImage();
            if (part != DownloadPart.Ppu) result.Add(main, false, partition, layout);
            if (part != DownloadPart.Main) result.Add(ppu, true, partition, layout);
            if (result.Image.Bytes.Count == 0) throw new InvalidDataException("所选固件在目标分区内没有可写数据。");
            return result;
        }
        void Add(HexImage source, bool ppuSource, AddressRange partition, FlashLayout layout)
        {
            if (source == null) throw new InvalidDataException("缺少所选部分的固件。");
            int accepted = 0;
            foreach (KeyValuePair<uint, byte> item in source.Bytes)
            {
                uint address = FlashLayout.Normalize(item.Key);
                // User configuration and boot headers are intentionally never modified.
                if (address >= 0xAE400000U && address < 0xAE410000U) { ++SkippedConfig; continue; }
                AddressRange sector = layout.Sector(address);
                if (sector == null || sector.Restricted) throw new InvalidDataException(String.Format("地址 0x{0:X8} 不是可写 Program Flash；不支持 RAM 下载或受限区写入。", item.Key));
                if (partition.Contains(address) != ppuSource) { ++SkippedOther; continue; }
                if ((!ppuSource && sector.Start < partition.End && sector.End > partition.Start) ||
                    (ppuSource && (sector.Start < partition.Start || sector.End > partition.End)))
                    throw new InvalidDataException("擦除扇区跨越另一部分固件，已阻止下载。");
                byte existing;
                if (Image.Bytes.TryGetValue(address, out existing) && existing != item.Value)
                    throw new InvalidDataException("缓存/非缓存地址别名存在冲突数据。");
                Image.Bytes[address] = item.Value;
                EraseSectors.Add(sector.Start);
                ++accepted;
            }
            if (accepted == 0) throw new InvalidDataException(ppuSource ? "PPU 固件没有 PPU Flash 数据。" : "主控固件没有主控 Flash 数据。");
        }
    }

    public sealed class Board
    {
        public int Index;
        public string Name, Chip;
        public override string ToString() { return Name + "  [" + Chip + "]"; }
    }

    public static class Toolchain
    {
        public static string FindFlasherDirectory(string acs)
        {
            string plugins = Path.Combine(acs, "plugins");
            if (!Directory.Exists(plugins)) throw new DirectoryNotFoundException("ACS 路径应指向包含 plugins 的 eclipse 文件夹。");
            string flash = Directory.GetDirectories(plugins, "com.ifx.ads2.flash_*").OrderByDescending(p => p).SelectMany(p => Directory.GetDirectories(p, "AurixFlasherSoftwareTool_*")).FirstOrDefault();
            if (flash == null || !File.Exists(Path.Combine(flash, "AURIXFlasher.exe"))) throw new FileNotFoundException("未找到 ACS 官方烧录器。");
            return flash;
        }
        public static string Enumerator(string acs)
        {
            string folder = Directory.GetDirectories(Path.Combine(acs, "plugins"), "com.rt.hightec.tcf.agent.launcher_*").OrderByDescending(p => p).FirstOrDefault();
            if (folder == null) throw new FileNotFoundException("未找到 lsmcdd 设备枚举工具。");
            return Path.Combine(folder, "res", "lsmcdd.exe");
        }
        public static string BuildTarget(ProjectInfo project, DownloadPart part)
        {
            if (part == DownloadPart.Both) return "all";
            string folder = part == DownloadPart.Main ? project.MainDirectory : project.PpuDirectory;
            string name = Path.GetFileName(folder), description = Path.Combine(folder, ".project");
            if (File.Exists(description))
            {
                XmlDocument xml = new XmlDocument();
                using (XmlReader reader = XmlReader.Create(description, new XmlReaderSettings { DtdProcessing = DtdProcessing.Prohibit, XmlResolver = null })) xml.Load(reader);
                XmlNode node = xml.SelectSingleNode("/projectDescription/name");
                if (node == null || String.IsNullOrWhiteSpace(node.InnerText)) throw new InvalidDataException("工程名称无效。");
                name = node.InnerText.Trim();
            }
            if (name.Contains("/") || name.Contains("\\")) throw new InvalidDataException("工程名称包含不支持的路径分隔符。");
            return "^" + Regex.Escape(name) + "$/^Debug$";
        }
        public static string Quote(string value)
        {
            if (value.IndexOf('"') >= 0 || value.IndexOf('\r') >= 0 || value.IndexOf('\n') >= 0) throw new ArgumentException("参数包含非法字符。");
            int trailing = value.Length - value.TrimEnd('\\').Length;
            return "\"" + value + new string('\\', trailing) + "\"";
        }
        public static string Run(string exe, string arguments, Action<string> log, out int exit, string toolPath = null, bool utf8 = false)
        {
            ProcessStartInfo info = new ProcessStartInfo(exe, arguments) { UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, RedirectStandardError = true, WorkingDirectory = System.IO.Path.GetDirectoryName(exe) };
            if (utf8) { info.StandardOutputEncoding = Encoding.UTF8; info.StandardErrorEncoding = Encoding.UTF8; }
            if (toolPath != null) info.EnvironmentVariables["PATH"] = Path.Combine(toolPath, "tools") + ";" + Path.Combine(toolPath, "tricore-gcc11", "bin") + ";" + Path.Combine(toolPath, "arc-llvm", "bin") + ";" + Environment.GetEnvironmentVariable("PATH");
            StringBuilder output = new StringBuilder();
            object gate = new object();
            using (Process p = new Process { StartInfo = info })
            {
                DataReceivedEventHandler receive = delegate(object sender, DataReceivedEventArgs e) {
                    if (e.Data == null) return;
                    lock (gate) { output.AppendLine(e.Data); if (log != null) log(e.Data); }
                };
                p.OutputDataReceived += receive; p.ErrorDataReceived += receive;
                p.Start(); p.BeginOutputReadLine(); p.BeginErrorReadLine(); p.WaitForExit();
                exit = p.ExitCode;
            }
            return output.ToString();
        }
        public static List<Board> Boards(string acs)
        {
            int exit;
            string text = Run(Enumerator(acs), "", null, out exit);
            if (exit != 0) throw new InvalidOperationException("调试器枚举失败：" + text);
            List<Board> boards = new List<Board>();
            foreach (Match m in Regex.Matches(text, "(?m)^\\s*(\\d+),\"([^\"]+)\",[^,]+,\"([^\"]+)\""))
                boards.Add(new Board { Index = Int32.Parse(m.Groups[1].Value), Name = m.Groups[2].Value, Chip = m.Groups[3].Value });
            return boards;
        }
        public static HexImage LoadFirmware(string path, bool ppu, string acs, string work, Action<string> log)
        {
            if (!File.Exists(path)) throw new FileNotFoundException("固件不存在，请先编译或手动选择。", path);
            if (System.IO.Path.GetExtension(path).Equals(".hex", StringComparison.OrdinalIgnoreCase)) return HexImage.Read(path);
            if (!System.IO.Path.GetExtension(path).Equals(".elf", StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("请选择 HEX 或 ELF 固件。");
            string converter = System.IO.Path.Combine(acs, ppu ? "arc-llvm\\bin\\llvm-objcopy.exe" : "tricore-gcc11\\bin\\tricore-elf-objcopy.exe");
            string converted = System.IO.Path.Combine(work, ppu ? "ppu-converted.hex" : "main-converted.hex");
            int exit;
            Run(converter, Quote(path) + " -O ihex " + Quote(converted), log, out exit);
            if (exit != 0) throw new InvalidDataException("ELF 转 HEX 失败。");
            return HexImage.Read(converted);
        }
        public static void AssertBoard(Board selected, string acs)
        {
            if (selected == null || !selected.Chip.Equals("TC4Dx", StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException("此版本仅支持 TC4Dx，请选择对应设备。");
            if (!Boards(acs).Any(b => b.Index == selected.Index && b.Name == selected.Name && b.Chip == selected.Chip))
                throw new InvalidOperationException("设备连接已变化，请重新刷新并选择设备。");
        }
    }
}
