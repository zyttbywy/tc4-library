using System;
using System.IO;
using System.Diagnostics;
using System.Globalization;
using System.Reflection;
using System.Windows.Forms;
using System.Xml;

namespace TC4Assistant
{
    public sealed partial class MainForm
    {
        readonly TextBox modelFile = new TextBox(), pythonFile = new TextBox();

        void AddDeploymentTabs(TableLayoutPanel page, params Control[] firmwareControls)
        {
            TabControl tabs = new TabControl { Dock = DockStyle.Fill };
            TabPage firmware = new TabPage("固件下载");
            TabPage models = new TabPage("模型部署");
            tabs.TabPages.Add(firmware);
            tabs.TabPages.Add(models);
            TableLayoutPanel firmwareLayout = new TableLayoutPanel { ColumnCount = 1, Dock = DockStyle.Fill, RowCount = 4 };
            foreach (int height in new[] { 73, 48, 58, 44 })
                firmwareLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, height));
            for (int i = 0; i < firmwareControls.Length; ++i)
            {
                page.Controls.Remove(firmwareControls[i]);
                firmwareLayout.Controls.Add(firmwareControls[i], 0, i);
            }
            firmware.Controls.Add(firmwareLayout);
            page.Controls.Add(tabs, 0, 2);
            page.SetRowSpan(tabs, 4);

            TableLayoutPanel form = Grid(3, 4);
            form.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 92));
            form.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            form.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 120));
            AddModelPath(form, "ONNX 模型", modelFile, 0, "ONNX 模型 (*.onnx)|*.onnx");
            AddModelPath(form, "Python 环境", pythonFile, 1, "Python (python.exe)|python.exe");

            Label hint = new Label
            {
                Dock = DockStyle.Fill,
                Text = "检查时自动识别模型类型。部署只更新工程的模型文件，编译和烧录请到「固件下载」。",
                TextAlign = System.Drawing.ContentAlignment.MiddleLeft
            };
            form.Controls.Add(hint, 0, 2);
            form.SetColumnSpan(hint, 3);
            FlowLayoutPanel actions = new FlowLayoutPanel { Dock = DockStyle.Fill };
            actions.Controls.Add(Button("检查模型", delegate { ModelJob(false); }));
            actions.Controls.Add(Button("部署", delegate { ModelJob(true); }));
            form.Controls.Add(actions, 0, 3);
            form.SetColumnSpan(actions, 3);
            models.Controls.Add(form);
        }

        void AddModelPath(TableLayoutPanel form, string label, TextBox box, int row, string filter)
        {
            AddLabel(form, label, 0, row);
            AddBox(form, box, 1, row);
            form.Controls.Add(Button("选择文件…", delegate {
                using (OpenFileDialog picker = new OpenFileDialog { Filter = filter, CheckFileExists = true })
                    if (picker.ShowDialog(this) == DialogResult.OK) box.Text = picker.FileName;
            }), 2, row);
        }

        void LoadModelSettings()
        {
            string installed = Path.Combine(appData, "python", "Scripts", "python.exe");
            if (File.Exists(installed)) pythonFile.Text = installed;
            try
            {
                XmlDocument doc = new XmlDocument();
                doc.Load(Path.Combine(appData, "model-settings.xml"));
                XmlNode node = doc.SelectSingleNode("/settings/python");
                if (node != null && File.Exists(node.InnerText)) pythonFile.Text = node.InnerText;
            }
            catch (IOException) { }
            catch (XmlException) { }
        }

        void SaveModelSettings()
        {
            XmlDocument doc = new XmlDocument();
            XmlElement root = doc.CreateElement("settings");
            doc.AppendChild(root);
            XmlElement python = doc.CreateElement("python");
            python.InnerText = pythonFile.Text.Trim();
            root.AppendChild(python);
            doc.Save(Path.Combine(appData, "model-settings.xml"));
        }

        void ModelJob(bool deploy)
        {
            string root = project.Text.Trim(), source = modelFile.Text.Trim(), python = pythonFile.Text.Trim();
            string acsDirectory = acs.Text.Trim();
            StartJob(deploy ? "模型部署" : "检查模型", delegate {
                if (!File.Exists(source)) throw new FileNotFoundException("请选择 ONNX 模型。");
                if (!File.Exists(python)) throw new FileNotFoundException("请选择已安装 onnx 的 python.exe。");
                ProjectInfo target = ProjectInfo.Find(root);
                string model = Path.Combine(target.PpuDirectory, "model.c");
                string config = Path.Combine(target.MainDirectory, "Devices", "Ppu", "ppu_model_config.h");
                if (!File.Exists(model) || !File.Exists(config))
                    throw new InvalidOperationException("此工程缺少 PPU 模型文件或主控模型配置，请选择带 PPU 调用库的 TC4 工程。");

                string working = Path.Combine(lastFolder, "converter");
                Directory.CreateDirectory(working);
                foreach (string name in new[] { "onnx2c.exe", "deploy_model.py", "check_model.py", "model_contract.py" })
                    ExtractResource(name, Path.Combine(working, name));
                string args = "-B -X utf8 " + Toolchain.Quote(Path.Combine(working, "deploy_model.py")) +
                    " --onnx " + Toolchain.Quote(Path.GetFullPath(source)) +
                    " --model-c " + Toolchain.Quote(model) + " --config " + Toolchain.Quote(config) +
                    " --work " + Toolchain.Quote(lastFolder) +
                    " --converter " + Toolchain.Quote(Path.Combine(working, "onnx2c.exe")) +
                    (deploy ? " --deploy" : " --acs " + Toolchain.Quote(acsDirectory) +
                        " --ppu-flash-origin 0x" + target.PpuFlashOrigin.ToString("X8") +
                        " --ppu-flash-bytes " + (target.PpuFlash.End - target.PpuFlash.Start).ToString(CultureInfo.InvariantCulture));
                Stopwatch time = Stopwatch.StartNew();
                int exit;
                Toolchain.Run(Path.GetFullPath(python), args, WriteLog, out exit, null, true);
                if (exit != 0) throw new InvalidOperationException(deploy ? "模型部署失败，具体原因见上方日志。" : "模型检查失败，具体原因见上方日志。");
                if (deploy)
                {
                    WriteLog("已更新 " + model);
                    WriteLog("已同步 " + config + "。旧文件备份在本次日志目录。");
                    WriteLog("请到「固件下载」编译后再烧录。");
                }
                else WriteLog("模型检查通过。完整固件的 Flash 和 RAM 占用请在「固件下载」编译确认。");
                WriteLog("模型处理耗时 " + time.Elapsed.TotalSeconds.ToString("F1") + " 秒。");
            });
        }

        static void ExtractResource(string name, string target)
        {
            using (Stream source = typeof(MainForm).Assembly.GetManifestResourceStream("TC4Assistant." + name))
            {
                if (source == null) throw new InvalidOperationException("应用缺少内置资源：" + name);
                using (FileStream output = File.Create(target)) source.CopyTo(output);
            }
        }
    }
}
