using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Forms;
using System.Xml;

[assembly: AssemblyTitle("TC4Assistant")]
[assembly: AssemblyProduct("TC4Assistant")]
[assembly: AssemblyVersion("1.0.0.0")]

namespace TC4Assistant
{
    static class Program
    {
        [STAThread]
        static void Main()
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainForm());
        }
    }

    public sealed partial class MainForm : Form
    {
        readonly TextBox project = new TextBox(), acs = new TextBox(), mainFile = new TextBox(), ppuFile = new TextBox();
        readonly ComboBox devices = new ComboBox();
        readonly RadioButton mainMode = new RadioButton(), ppuMode = new RadioButton(), bothMode = new RadioButton();
        readonly CheckBox autoRun = new CheckBox();
        readonly CheckBox cleanBuild = new CheckBox();
        readonly Label summary = new Label(), status = new Label();
        readonly RichTextBox log = new RichTextBox();
        readonly ProgressBar progress = new ProgressBar();
        readonly List<Control> inputs = new List<Control>();
        readonly object logGate = new object();
        readonly StringBuilder pendingLog = new StringBuilder();
        readonly System.Windows.Forms.Timer logTimer = new System.Windows.Forms.Timer();
        readonly string appData = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "TC4Downloader");
        bool busy;
        string jobLog, lastFolder, loadedProject, jobTitle;
        DateTime jobStarted;

        public MainForm()
        {
            Text = "TC4Assistant";
            Font = new Font("Microsoft YaHei UI", 9F);
            BackColor = Color.FromArgb(242, 245, 249);
            StartPosition = FormStartPosition.CenterScreen;
            Size = new Size(1120, 850); MinimumSize = new Size(980, 760);
            AutoScaleMode = AutoScaleMode.Dpi;
            TableLayoutPanel page = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 9, Padding = new Padding(20, 10, 20, 12) };
            foreach (float height in new float[] { 66, 126, 88, 62, 65, 48, 27 }) page.RowStyles.Add(new RowStyle(SizeType.Absolute, height));
            page.RowStyles.Add(new RowStyle(SizeType.Percent, 100)); page.RowStyles.Add(new RowStyle(SizeType.Absolute, 28));
            Controls.Add(page);

            Panel heading = new Panel { Dock = DockStyle.Fill };
            heading.Controls.Add(new Label { Text = "TC4Assistant", Font = new Font(Font.FontFamily, 21F, FontStyle.Bold), ForeColor = Color.FromArgb(21, 42, 68), Location = new Point(0, 0), AutoSize = true });
            heading.Controls.Add(new Label { Text = "选择工程与固件，分别更新主控或 PPU。写入后自动读回校验。", Location = new Point(2, 42), AutoSize = true, ForeColor = Color.DimGray });
            page.Controls.Add(heading, 0, 0);

            TableLayoutPanel paths = Grid(4, 3);
            paths.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 78)); paths.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            paths.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 90)); paths.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 96));
            AddLabel(paths, "工程目录", 0, 0); AddBox(paths, project, 1, 0); paths.SetColumnSpan(project, 2);
            paths.Controls.Add(Button("选择工程…", ChooseProject), 3, 0);
            AddLabel(paths, "ACS 工具链", 0, 1); AddBox(paths, acs, 1, 1); paths.SetColumnSpan(acs, 2);
            paths.Controls.Add(Button("选择 ACS…", ChooseAcs), 3, 1);
            AddLabel(paths, "目标设备", 0, 2);
            devices.DropDownStyle = ComboBoxStyle.DropDownList; devices.Dock = DockStyle.Fill; devices.Margin = new Padding(0, 5, 8, 5);
            paths.Controls.Add(devices, 1, 2); paths.SetColumnSpan(devices, 2); inputs.Add(devices);
            paths.Controls.Add(Button("刷新设备", RefreshDevices), 3, 2);
            page.Controls.Add(paths, 0, 1);

            TableLayoutPanel files = Grid(3, 2);
            files.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 78)); files.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100)); files.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 96));
            AddLabel(files, "主控固件", 0, 0); AddBox(files, mainFile, 1, 0); files.Controls.Add(Button("选择文件…", delegate { PickFirmware(mainFile); }), 2, 0);
            AddLabel(files, "PPU 固件", 0, 1); AddBox(files, ppuFile, 1, 1); files.Controls.Add(Button("选择文件…", delegate { PickFirmware(ppuFile); }), 2, 1);
            page.Controls.Add(files, 0, 2);

            FlowLayoutPanel modes = new FlowLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(6, 12, 0, 0), WrapContents = false };
            mainMode.Text = "仅主控"; ppuMode.Text = "仅 PPU"; bothMode.Text = "主控 + PPU";
            foreach (RadioButton r in new RadioButton[] { mainMode, ppuMode, bothMode })
            {
                r.AutoSize = true; r.Margin = new Padding(0, 4, 30, 0); inputs.Add(r); modes.Controls.Add(r);
            }
            mainMode.Checked = true;
            autoRun.Text = "完成后复位运行"; autoRun.Checked = true; autoRun.AutoSize = true; autoRun.Margin = new Padding(30, 4, 0, 0);
            modes.Controls.Add(autoRun); inputs.Add(autoRun);
            cleanBuild.Text = "全量重编译（较慢）"; cleanBuild.AutoSize = true; cleanBuild.Margin = new Padding(24, 4, 0, 0);
            modes.Controls.Add(cleanBuild); inputs.Add(cleanBuild);
            page.Controls.Add(modes, 0, 3);

            summary.Dock = DockStyle.Fill; summary.Padding = new Padding(12, 6, 8, 4); summary.BackColor = Color.FromArgb(229, 237, 249);
            summary.ForeColor = Color.FromArgb(35, 66, 110); summary.Text = "先选择工程，再刷新设备。支持当前 TC4Dx 主控 + PPU 双工程布局。\n下载前会核对 PPU 分区和擦除扇区；不执行整片擦除，不写 UCB。";
            page.Controls.Add(summary, 0, 4);

            FlowLayoutPanel actions = new FlowLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(0, 4, 0, 0), WrapContents = false };
            Button flash = Button("下载所选", delegate { FirmwareJob(false); }); flash.BackColor = Color.FromArgb(33, 99, 207); flash.ForeColor = Color.White; flash.FlatStyle = FlatStyle.Flat; flash.Width = 135;
            actions.Controls.Add(flash);
            actions.Controls.Add(Button("预览地址", Preview)); actions.Controls.Add(Button("仅读回校验", delegate { FirmwareJob(true); }));
            actions.Controls.Add(Button("编译所选", Build)); actions.Controls.Add(Button("打开日志", delegate {
                Directory.CreateDirectory(Path.Combine(appData, "jobs")); Process.Start("explorer.exe", Toolchain.Quote(lastFolder ?? Path.Combine(appData, "jobs")));
            }));
            page.Controls.Add(actions, 0, 5);
            Panel state = new Panel { Dock = DockStyle.Fill };
            progress.Dock = DockStyle.Right; progress.Width = 150; progress.Height = 15; progress.Visible = false; progress.Style = ProgressBarStyle.Marquee;
            status.Text = "就绪"; status.Dock = DockStyle.Fill; status.ForeColor = Color.FromArgb(55, 80, 110);
            state.Controls.Add(status); state.Controls.Add(progress); page.Controls.Add(state, 0, 6);

            log.ReadOnly = true; log.Dock = DockStyle.Fill; log.BackColor = Color.FromArgb(23, 31, 45); log.ForeColor = Color.FromArgb(217, 226, 240);
            log.Font = new Font("Consolas", 9F); log.BorderStyle = BorderStyle.None; log.WordWrap = false;
            page.Controls.Add(log, 0, 7);
            page.Controls.Add(new Label { Text = "单独下载只限定写入分区；复位会影响整颗芯片。PPU 必须由兼容的主控程序初始化并启动。", Dock = DockStyle.Fill, ForeColor = Color.DimGray, TextAlign = ContentAlignment.MiddleLeft }, 0, 8);
            AddDeploymentTabs(page, files, modes, summary, actions);
            LoadModelSettings();
            LoadSettings();
            logTimer.Interval = 120;
            logTimer.Tick += delegate {
                FlushLog();
                if (busy) status.Text = jobTitle + "… " + (DateTime.UtcNow - jobStarted).ToString(@"mm\:ss");
            };
            logTimer.Start();
            project.Leave += delegate {
                if (!busy && !String.Equals(project.Text.Trim(), loadedProject, StringComparison.OrdinalIgnoreCase) &&
                    (Directory.Exists(project.Text.Trim()) || File.Exists(project.Text.Trim()))) Discover();
            };
            FormClosing += delegate(object sender, FormClosingEventArgs e) { if (busy) { e.Cancel = true; MessageBox.Show(this, "操作尚未结束，请等待日志给出结果后再关闭。", Text); } else SaveSettings(); };
            Shown += delegate { WriteLog("就绪。刷新设备仅枚举连接；点击下载或校验才会连接目标。", false); };
        }

        TableLayoutPanel Grid(int cols, int rows)
        {
            TableLayoutPanel p = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = cols, RowCount = rows, BackColor = Color.White, Padding = new Padding(8, 3, 8, 3), Margin = new Padding(0, 3, 0, 4) };
            for (int i = 0; i < rows; ++i) p.RowStyles.Add(new RowStyle(SizeType.Percent, 100F / rows));
            return p;
        }
        void AddLabel(TableLayoutPanel panel, string text, int col, int row) { panel.Controls.Add(new Label { Text = text, Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleLeft, AutoSize = false }, col, row); }
        void AddBox(TableLayoutPanel panel, TextBox box, int col, int row)
        {
            box.Dock = DockStyle.Fill; box.Margin = new Padding(0, 5, 8, 4); panel.Controls.Add(box, col, row); inputs.Add(box);
        }
        Button Button(string text, Action action)
        {
            Button b = new Button { Text = text, Width = 112, Height = 33, Dock = DockStyle.None, Margin = new Padding(0, 2, 8, 2), FlatStyle = FlatStyle.System };
            b.Click += delegate { action(); }; inputs.Add(b); return b;
        }
        void ChooseProject()
        {
            using (FolderBrowserDialog picker = new FolderBrowserDialog { Description = "选择 TC4 工作区，或其中的主控 / PPU 工程目录", ShowNewFolderButton = false, SelectedPath = Directory.Exists(project.Text) ? project.Text : "" })
                if (picker.ShowDialog(this) == DialogResult.OK) { project.Text = picker.SelectedPath; Discover(); }
        }
        void ChooseAcs()
        {
            using (FolderBrowserDialog picker = new FolderBrowserDialog { Description = "选择 ACS 的 eclipse 文件夹", ShowNewFolderButton = false })
                if (picker.ShowDialog(this) == DialogResult.OK) { acs.Text = picker.SelectedPath; devices.Items.Clear(); SaveSettings(); }
        }
        void PickFirmware(TextBox box)
        {
            using (OpenFileDialog picker = new OpenFileDialog { Filter = "固件 (*.hex;*.elf)|*.hex;*.elf", CheckFileExists = true })
                if (picker.ShowDialog(this) == DialogResult.OK) box.Text = picker.FileName;
        }
        void Discover()
        {
            try
            {
                ProjectInfo p = ProjectInfo.Find(project.Text);
                project.Text = p.Root; loadedProject = p.Root; mainFile.Text = p.MainFirmware; ppuFile.Text = p.PpuFirmware;
                summary.Text = "已识别主控 " + Path.GetFileName(p.MainDirectory) + " / PPU " + Path.GetFileName(p.PpuDirectory) + "\nPPU 独立 Flash：" + p.PpuFlash + "（非缓存地址）";
                SaveSettings();
            }
            catch (Exception ex) { MessageBox.Show(this, ex.Message, "工程识别失败", MessageBoxButtons.OK, MessageBoxIcon.Error); }
        }
        void RefreshDevices()
        {
            string toolPath = acs.Text.Trim();
            StartJob("枚举设备", delegate {
                List<Board> boards = Toolchain.Boards(toolPath);
                Ui(delegate {
                    devices.Items.Clear(); foreach (Board b in boards) devices.Items.Add(b);
                    if (devices.Items.Count > 0) devices.SelectedIndex = 0;
                });
                WriteLog(boards.Count == 0 ? "未发现目标。请检查板卡供电、USB 调试连接和 TAS 服务。" : "发现 " + boards.Count + " 个设备。");
                foreach (Board b in boards) WriteLog(b.ToString());
            });
        }

        sealed class Request
        {
            public string Root, Acs, Main, Ppu;
            public DownloadPart Part;
            public Board Board;
            public bool Run, Clean;
        }
        Request ReadRequest() { return new Request { Root = project.Text.Trim(), Acs = acs.Text.Trim(), Main = mainFile.Text.Trim(), Ppu = ppuFile.Text.Trim(), Part = ppuMode.Checked ? DownloadPart.Ppu : bothMode.Checked ? DownloadPart.Both : DownloadPart.Main, Board = devices.SelectedItem as Board, Run = autoRun.Checked, Clean = cleanBuild.Checked }; }
        PreparedImage Analyze(Request r)
        {
            ProjectInfo p = ProjectInfo.Find(r.Root);
            FlashLayout layout = FlashLayout.Load(r.Acs);
            HexImage main = r.Part == DownloadPart.Ppu ? null : Toolchain.LoadFirmware(r.Main, false, r.Acs, lastFolder, WriteLog);
            HexImage ppu = r.Part == DownloadPart.Main ? null : Toolchain.LoadFirmware(r.Ppu, true, r.Acs, lastFolder, WriteLog);
            PreparedImage prepared = PreparedImage.Prepare(main, ppu, r.Part, p.PpuFlash, layout);
            prepared.Path = Path.Combine(lastFolder, "selected-part.hex"); prepared.Image.Write(prepared.Path);
            using (SHA256 sha = SHA256.Create()) prepared.Sha256 = BitConverter.ToString(sha.ComputeHash(File.ReadAllBytes(prepared.Path))).Replace("-", "");
            string part = r.Part == DownloadPart.Main ? "仅主控" : r.Part == DownloadPart.Ppu ? "仅 PPU" : "主控 + PPU";
            string text = String.Format("{0} · {1:N0} 字节 · {2} 个擦除扇区\nPPU 分区 {3}；跳过 UCB {4:N0} 字节 / 非所选分区 {5:N0} 字节", part, prepared.Image.Bytes.Count, prepared.EraseSectors.Count, p.PpuFlash, prepared.SkippedConfig, prepared.SkippedOther);
            Ui(delegate { summary.Text = text; }); WriteLog(text);
            WriteLog("写入扇区：" + String.Join(", ", prepared.EraseSectors.Select(x => "0x" + x.ToString("X8"))));
            WriteLog("镜像 SHA-256：" + prepared.Sha256);
            WriteLog("预处理镜像：" + prepared.Path);
            File.WriteAllText(Path.Combine(lastFolder, "preview.txt"), text + Environment.NewLine + "SHA256=" + prepared.Sha256 + Environment.NewLine, new UTF8Encoding(false));
            return prepared;
        }
        void Preview() { Request r = ReadRequest(); StartJob("分析固件（不连接目标）", delegate { Analyze(r); WriteLog("预览完成，未连接或写入设备。"); }); }
        void FirmwareJob(bool verifyOnly)
        {
            Request r = ReadRequest();
            StartJob(verifyOnly ? "读回校验" : "下载并校验", delegate {
                // Never use the cached preview: re-read and validate everything immediately before writing.
                WriteFirmware(r, verifyOnly);
            });
        }
        void WriteFirmware(Request r, bool verifyOnly)
        {
            WritePreparedFirmware(r, Analyze(r), verifyOnly);
        }
        void WritePreparedFirmware(Request r, PreparedImage image, bool verifyOnly)
        {
            Toolchain.AssertBoard(r.Board, r.Acs);
            string flasher = Path.Combine(Toolchain.FindFlasherDirectory(r.Acs), "AURIXFlasher.exe");
            string args = "-gui off -hex " + Toolchain.Quote(image.Path) + " -id " + r.Board.Index +
                (verifyOnly ? " -erase off -prog off" : " -erase on -prog on") +
                " -ver on -ucb off -connect 6 -start " + (r.Run ? "on" : "off") +
                " -log " + Toolchain.Quote(Path.Combine(lastFolder, "flasher.xml"));
            WriteLog("设备：" + r.Board); WriteLog("调用官方烧录器：" + args);
            int exit;
            string output = Toolchain.Run(flasher, args, WriteLog, out exit);
            if (exit != 0 || !output.Contains("AURIXFlasher Exit Status: Pass") || !output.Contains("Flash memory matches expected value"))
                throw new InvalidOperationException("官方烧录器未报告校验成功。请查看日志；如果 ACS 正在调试，请先结束调试会话。");
            WriteLog(verifyOnly ? "校验通过：Flash 与所选镜像一致。" : "下载完成，写入后读回校验通过。");
            WriteLog(r.Run ? "已请求烧录器复位运行；屏幕和应用行为需在实板确认。" : "目标保持暂停，可由调试器接管或手动复位。");
        }
        void Build()
        {
            Request r = ReadRequest();
            string partName = r.Part == DownloadPart.Main ? "仅主控" : r.Part == DownloadPart.Ppu ? "仅 PPU" : "主控 + PPU";
            StartJob((r.Clean ? "全量重编译" : "增量编译") + "（" + partName + "）", delegate {
                BuildFirmware(r);
                Ui(Discover);
            });
        }

        void BuildFirmware(Request r)
        {
            ProjectInfo p = ProjectInfo.Find(r.Root);
            string launcher = Path.Combine(r.Acs, "AURIX-configuration-studioc.exe");
            if (!File.Exists(launcher)) throw new FileNotFoundException("未找到 ACS 命令行启动器。", launcher);
            string ini = Path.Combine(lastFolder, "headless.ini");
            File.WriteAllLines(ini, File.ReadAllLines(Path.Combine(r.Acs, "AURIX-configuration-studio.ini")).Where(s => s != "-showlocation"), Encoding.ASCII);
            string workspaceKey;
            using (SHA256 hash = SHA256.Create()) workspaceKey = BitConverter.ToString(hash.ComputeHash(Encoding.UTF8.GetBytes(p.Root.ToLowerInvariant() + "|" + r.Acs.ToLowerInvariant()))).Replace("-", "").Substring(0, 24);
            string workspace = Path.Combine(appData, "build-workspaces", workspaceKey);
            Directory.CreateDirectory(workspace);
            string buildTarget = Toolchain.BuildTarget(p, r.Part);
            WriteLog("编译范围：" + r.Part + "；ACS 目标：" + buildTarget + "。编译不会写入设备。");
            WriteLog(r.Clean ? "全量模式：清理后重编译所选目标及 ACS 必需依赖。" : "增量模式：保留构建缓存，仅编译发生变化的文件。首次导入工程仍需初始化。" );
            if (r.Part == DownloadPart.Main) WriteLog("主控工程引用 PPU，ACS 可能自动检查 PPU 构建依赖。Nothing to be done 表示没有重编译；这也不会下载 PPU。");
            string args = "--launcher.ini " + Toolchain.Quote(ini) + " -nosplash --launcher.suppressErrors -application org.eclipse.cdt.managedbuilder.core.headlessbuild -data " + Toolchain.Quote(workspace) +
                " -import " + Toolchain.Quote(p.PpuDirectory) + " -import " + Toolchain.Quote(p.MainDirectory) + " -no-indexer -printErrorMarkers " + (r.Clean ? "-cleanBuild " : "-build ") + Toolchain.Quote(buildTarget);
            int exit;
            string output = Toolchain.Run(launcher, args, WriteLog, out exit, r.Acs);
            if ((exit != 0 || !output.Contains("Headless build completed successfully")) &&
                PpuSourcesRecovered(output))
            {
                WriteLog("ACS 首轮用了旧的 PPU 文件清单，随后已经补齐并成功链接。重试一次以清除首轮错误。");
                string retry = args.Replace(" -cleanBuild ", " -build ");
                output = Toolchain.Run(launcher, retry, WriteLog, out exit, r.Acs);
            }
            if (exit != 0 || !output.Contains("Headless build completed successfully"))
            {
                string error = output.Split('\n').Select(line => line.Trim())
                    .FirstOrDefault(line => line.IndexOf("error:", StringComparison.OrdinalIgnoreCase) >= 0);
                throw new InvalidOperationException(error == null ? "编译未成功，请检查日志。" : "编译未成功：" + error);
            }
            WriteLog(r.Clean ? "全量编译完成。" : "增量编译完成；未修改的文件保留原有编译结果。");
        }

        static bool PpuSourcesRecovered(string output)
        {
            int missing = output.LastIndexOf("ld.lld: error: undefined symbol: ppu_model_", StringComparison.Ordinal);
            return missing >= 0 &&
                   output.IndexOf("Finished building target: TC4_PPU.elf", missing, StringComparison.Ordinal) >= 0;
        }

        async void StartJob(string title, Action work)
        {
            if (busy) return;
            jobTitle = title; jobStarted = DateTime.UtcNow;
            busy = true; foreach (Control c in inputs) c.Enabled = false; progress.Visible = true;
            status.Text = title + "…"; status.ForeColor = Color.FromArgb(55, 80, 110);
            lastFolder = Path.Combine(appData, "jobs", DateTime.Now.ToString("yyyyMMdd_HHmmss_fff"));
            Directory.CreateDirectory(lastFolder); jobLog = Path.Combine(lastFolder, "operation.log");
            WriteLog("──────── " + title + " ────────");
            try
            {
                SaveSettings(); await Task.Run(work);
                status.Text = title + "：完成（" + (DateTime.UtcNow - jobStarted).TotalSeconds.ToString("F1") + " 秒）"; status.ForeColor = Color.FromArgb(25, 125, 80);
            }
            catch (Exception ex)
            {
                WriteLog("失败：" + ex.Message); status.Text = title + "：失败，详见日志"; status.ForeColor = Color.Firebrick;
            }
            finally { busy = false; foreach (Control c in inputs) c.Enabled = true; progress.Visible = false; }
        }
        void Ui(Action action) { if (IsDisposed) return; if (InvokeRequired) BeginInvoke(action); else action(); }
        void WriteLog(string message) { WriteLog(message, true); }
        void WriteLog(string message, bool save)
        {
            string line = "[" + DateTime.Now.ToString("HH:mm:ss") + "] " + message + Environment.NewLine;
            lock (logGate)
            {
                if (save && jobLog != null) File.AppendAllText(jobLog, line, new UTF8Encoding(false));
                pendingLog.Append(line);
            }
        }
        void FlushLog()
        {
            string batch;
            lock (logGate) { if (pendingLog.Length == 0) return; batch = pendingLog.ToString(); pendingLog.Clear(); }
            if (log.TextLength + batch.Length > 350000)
            {
                string combined = log.Text + batch;
                log.Text = "[界面保留最近日志；完整输出请点打开日志。]" + Environment.NewLine + combined.Substring(Math.Max(0, combined.Length - 200000));
            }
            else log.AppendText(batch);
            log.SelectionStart = log.TextLength; log.ScrollToCaret();
        }
        void LoadSettings()
        {
            acs.Text = "C:\\Infineon\\AURIX-Configuration-Studio-1.0.22\\eclipse";
            try
            {
                XmlDocument d = new XmlDocument(); d.Load(Path.Combine(appData, "settings.xml"));
                project.Text = d.SelectSingleNode("/settings/project").InnerText; acs.Text = d.SelectSingleNode("/settings/acs").InnerText;
            }
            catch { }
            if (String.IsNullOrWhiteSpace(project.Text))
            {
                foreach (string start in new string[] { Environment.CurrentDirectory, AppDomain.CurrentDomain.BaseDirectory })
                {
                    DirectoryInfo dir = new DirectoryInfo(start);
                    for (int depth = 0; dir != null && depth < 6; ++depth, dir = dir.Parent)
                        if (Directory.Exists(Path.Combine(dir.FullName, "TC4")) && Directory.Exists(Path.Combine(dir.FullName, "TC4_PPU"))) { project.Text = dir.FullName; break; }
                    if (project.Text.Length > 0) break;
                }
            }
            if (Directory.Exists(project.Text)) Discover();
        }
        void SaveSettings()
        {
            Directory.CreateDirectory(appData); XmlDocument d = new XmlDocument(); XmlElement root = d.CreateElement("settings"); d.AppendChild(root);
            XmlElement p = d.CreateElement("project"); p.InnerText = project.Text; root.AppendChild(p);
            XmlElement a = d.CreateElement("acs"); a.InnerText = acs.Text; root.AppendChild(a);
            d.Save(Path.Combine(appData, "settings.xml"));
            SaveModelSettings();
        }
    }
}
