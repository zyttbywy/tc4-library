using System;
using System.IO;
using System.Linq;
using System.Text;

namespace TC4Assistant
{
    static class Tests
    {
        static int checks;
        static string temp;
        static void Check(bool ok, string message) { if (!ok) throw new Exception(message); ++checks; }
        static void Reject(Action action, string message)
        {
            bool rejected = false; try { action(); } catch (InvalidDataException) { rejected = true; }
            Check(rejected, message);
        }
        static HexImage Image(uint address, params byte[] bytes)
        {
            HexImage image = new HexImage(); for (int i = 0; i < bytes.Length; ++i) image.Bytes[address + (uint)i] = bytes[i]; return image;
        }
        static string Fixture(string name, params string[] lines)
        {
            string path = Path.Combine(temp, name); File.WriteAllLines(path, lines, Encoding.ASCII); return path;
        }
        static FlashLayout Layout()
        {
            FlashLayout layout = new FlashLayout();
            for (uint start = 0xA1200000; start < 0xA1480000; start += 0x80000)
                layout.Sectors.Add(new AddressRange(start, start + 0x80000));
            return layout;
        }
        static void Parser()
        {
            HexImage image = new HexImage();
            foreach (uint address in new uint[] { 0, 0xFFFF, 0x10000, 0x81300000, 0x8130FFFF, 0x81310000, 0xFFFFFFFE, 0xFFFFFFFF }) image.Bytes[address] = (byte)address;
            string path = Path.Combine(temp, "roundtrip.hex"); image.Write(path);
            Check(image.Bytes.SequenceEqual(HexImage.Read(path).Bytes), "HEX boundary round-trip failed");
            string eof = HexImage.Record(1, 0, new byte[0]);
            string data = HexImage.Record(0, 0, new byte[] { 1, 2, 3 });
            Reject(delegate { HexImage.Read(Fixture("checksum.hex", data.Substring(0, data.Length - 2) + "00", eof)); }, "Bad checksum accepted");
            Reject(delegate { HexImage.Read(Fixture("no-eof.hex", data)); }, "Missing EOF accepted");
            Reject(delegate { HexImage.Read(Fixture("after-eof.hex", data, eof, data)); }, "Data after EOF accepted");
            Reject(delegate { HexImage.Read(Fixture("conflict.hex", data, HexImage.Record(0, 0, new byte[] { 9 }), eof)); }, "Conflicting addresses accepted");
            Reject(delegate { HexImage.Read(Fixture("cross.hex", HexImage.Record(0, 65535, new byte[] { 1, 2 }), eof)); }, "64K overflow accepted");
            Check(HexImage.Read(Fixture("segment.hex", HexImage.Record(2, 0, new byte[] { 0x12, 0x34 }), data, eof)).Bytes.ContainsKey(0x12340), "Segment address incorrectly decoded");
            Check(HexImage.Read(Fixture("start.hex", data, HexImage.Record(5, 0, new byte[] { 0x80, 0, 0, 0 }), eof)).Bytes.Count == 3, "ELF start-address record broke Flash data");
        }
        static void Partition()
        {
            FlashLayout layout = Layout(); AddressRange ppu = new AddressRange(0xA1300000, 0xA1400000);
            HexImage combined = Image(0x81200100, 1, 2, 3);
            combined.Bytes[0x81300100] = 4;
            combined.Bytes[0xAE404800] = 99;
            PreparedImage main = PreparedImage.Prepare(combined, null, DownloadPart.Main, ppu, layout);
            Check(main.Image.Bytes.Count == 3 && main.SkippedOther == 1 && main.SkippedConfig == 1, "Main partition filtering failed");
            Check(main.Image.Bytes.Keys.All(a => !ppu.Contains(a)) && main.EraseSectors.All(a => a < ppu.Start), "Main erase would affect PPU");
            PreparedImage p = PreparedImage.Prepare(null, combined, DownloadPart.Ppu, ppu, layout);
            Check(p.Image.Bytes.Count == 1 && p.Image.Bytes.Keys.All(ppu.Contains), "PPU partition filtering failed");
            Check(p.EraseSectors.All(a => a >= ppu.Start && a < ppu.End), "PPU erase would affect main");
            PreparedImage both = PreparedImage.Prepare(combined, combined, DownloadPart.Both, ppu, layout);
            Check(both.Image.Bytes.Count == 4, "Combined download duplicated or lost data");
            Reject(delegate { layout.ValidatePartition(new AddressRange(0xA1300100, 0xA1400000)); }, "Unaligned partition accepted");
            Reject(delegate { layout.ValidatePartition(new AddressRange(0xA1300000, 0xA1500000)); }, "Out-of-map partition accepted");
            layout.Sectors.Single(s => s.Start == ppu.Start).Restricted = true;
            Reject(delegate { layout.ValidatePartition(ppu); }, "Restricted partition accepted");
            layout = Layout();
            Reject(delegate { PreparedImage.Prepare(Image(0x92080000, 5), null, DownloadPart.Main, ppu, layout); }, "RAM image accepted as Flash");
            HexImage aliases = Image(0x81200100, 1); aliases.Bytes[0xA1200100] = 2;
            Reject(delegate { PreparedImage.Prepare(aliases, null, DownloadPart.Main, ppu, layout); }, "Conflicting Flash aliases accepted");
            Reject(delegate { PreparedImage.Prepare(null, Image(0x81200100, 1), DownloadPart.Ppu, ppu, layout); }, "Wrong PPU image accepted");
        }
        static void RealProject(string root)
        {
            ProjectInfo project = ProjectInfo.Find(root);
            Check(project.PpuFlash.Start == 0xA1280000 && project.PpuFlash.End == 0xA1400000, "Actual project PPU layout mismatch");
            Check(ProjectInfo.Find(project.MainDirectory).Root == project.Root, "Main directory selection failed");
            Check(ProjectInfo.Find(Path.Combine(project.PpuDirectory, ".project")).Root == project.Root, "Project file selection failed");
            Check(Toolchain.BuildTarget(project, DownloadPart.Main) == "^TC4$/^Debug$", "Main-only build selects wrong target");
            Check(Toolchain.BuildTarget(project, DownloadPart.Ppu) == "^TC4_PPU$/^Debug$", "PPU-only build selects wrong target");
            Check(Toolchain.BuildTarget(project, DownloadPart.Both) == "all", "Combined build target incorrect");
            string acs = "C:\\Infineon\\AURIX-Configuration-Studio-1.0.22\\eclipse";
            FlashLayout layout = FlashLayout.Load(acs);
            HexImage main = HexImage.Read(project.MainFirmware), ppu = HexImage.Read(project.PpuFirmware);
            PreparedImage m = PreparedImage.Prepare(main, null, DownloadPart.Main, project.PpuFlash, layout);
            PreparedImage p = PreparedImage.Prepare(null, ppu, DownloadPart.Ppu, project.PpuFlash, layout);
            PreparedImage both = PreparedImage.Prepare(main, ppu, DownloadPart.Both, project.PpuFlash, layout);
            Check(m.SkippedConfig > 0, "Actual UCB data was not excluded");
            Check(p.Image.Bytes.Count == ppu.Bytes.Count, "Actual PPU firmware lost Flash data");
            Check(!m.EraseSectors.Intersect(p.EraseSectors).Any(), "Actual main/PPU erase sectors overlap");
            Check(both.Image.Bytes.Count == m.Image.Bytes.Count + p.Image.Bytes.Count, "Combined firmware size mismatch");
            foreach (PreparedImage image in new PreparedImage[] { m, p, both })
            {
                string path = Path.Combine(temp, "actual-" + image.Image.Bytes.Count + ".hex"); image.Image.Write(path);
                Check(image.Image.Bytes.SequenceEqual(HexImage.Read(path).Bytes), "Prepared firmware did not round-trip");
            }
            int exit;
            HexImage converted = Toolchain.LoadFirmware(Path.ChangeExtension(project.PpuFirmware, ".elf"), true, acs, temp, null);
            Check(converted.Bytes.SequenceEqual(ppu.Bytes), "PPU ELF-to-HEX conversion changed data");
            converted = Toolchain.LoadFirmware(Path.ChangeExtension(project.MainFirmware, ".elf"), false, acs, temp, null);
            Check(converted.Bytes.SequenceEqual(main.Bytes), "Main ELF-to-HEX conversion changed data");
            string output = Toolchain.Run(Environment.GetEnvironmentVariable("COMSPEC"), "/c exit 7", null, out exit);
            Check(exit == 7, "Process exit code not propagated");
        }
        static void ProjectGuards()
        {
            string root = Path.Combine(temp, "project-layout"), main = Path.Combine(root, "Host"), ppu = Path.Combine(root, "Ppu");
            Directory.CreateDirectory(main); Directory.CreateDirectory(ppu);
            File.WriteAllText(Path.Combine(main, ".cproject"), "tricore.gcc");
            File.WriteAllText(Path.Combine(ppu, ".cproject"), "toolchain.ppu.arc");
            File.WriteAllText(Path.Combine(ppu, "ppu.lsl"), "PFLASH5.PPU : ORIGIN = 0x81300000, LENGTH = 1024K");
            Reject(delegate { ProjectInfo.Find(root); }, "Project without main reservation accepted");
            string linker = Path.Combine(main, "memory.lsl");
            File.WriteAllText(linker, "pfls5_ppu(rx): org = 0x81300000, len = 512K\nCORE_SEC(.ppu_code) (NOLOAD)");
            Reject(delegate { ProjectInfo.Find(root); }, "Mismatched main/PPU partitions accepted");
            File.WriteAllText(linker, "pfls5_ppu(rx): org = 0x81300000, len = 1024K\nCORE_SEC(.ppu_code) (NOLOAD)");
            Check(ProjectInfo.Find(root).PpuFlash.Start == 0xA1300000, "Consistent independent project rejected");
            File.WriteAllText(Path.Combine(main, ".project"), "<projectDescription><name>Different.Name+1</name></projectDescription>");
            Check(Toolchain.BuildTarget(ProjectInfo.Find(root), DownloadPart.Main) == @"^Different\.Name\+1$/^Debug$", "Build ignores actual project name or regex escaping");
            string extra = Path.Combine(root, "OtherHost"); Directory.CreateDirectory(extra); File.WriteAllText(Path.Combine(extra, ".cproject"), "tricore.gcc");
            Reject(delegate { ProjectInfo.Find(root); }, "Ambiguous project silently selected");
            File.WriteAllText(Path.Combine(extra, ".cproject"), "not-a-tricore-project");
            File.WriteAllText(Path.Combine(ppu, "ppu.lsl"), "PFLASH5.PPU : ORIGIN = 0x81300000, LENGTH = 1024K + 512K");
            Reject(delegate { ProjectInfo.Find(root); }, "Arithmetic linker length silently truncated");
            File.WriteAllText(Path.Combine(ppu, "ppu.lsl"), "PFLASH5.PPU : ORIGIN = 0x81280000, LENGTH = 1536K");
            File.WriteAllText(linker, "pfls5_ppu(rx): org = 0x81280000, len = 1536K\nCORE_SEC(.ppu_code) (NOLOAD)");
            ProjectInfo expanded = ProjectInfo.Find(root);
            Check(expanded.PpuFlashOrigin == 0x81280000 && expanded.PpuFlash.End - expanded.PpuFlash.Start == 1536 * 1024,
                "Expanded Flash partition not exposed to the model check");
            Check(Toolchain.Quote("C:\\") == "\"C:\\\\\"", "Trailing directory separator escaping failed");
        }
        static int Main(string[] args)
        {
            try
            {
                temp = Path.Combine(Path.GetTempPath(), "TC4AssistantTests-" + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(temp);
                Parser(); Partition(); ProjectGuards();
                if (args.Length > 0) RealProject(args[0]);
                Console.WriteLine("PASS: " + checks + " checks. No hardware write operations performed."); return 0;
            }
            catch (Exception ex) { Console.Error.WriteLine(ex.ToString()); return 1; }
        }
    }
}
