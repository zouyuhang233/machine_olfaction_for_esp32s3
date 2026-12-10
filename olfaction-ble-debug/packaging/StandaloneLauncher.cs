using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;

[assembly: AssemblyTitle("食物新鲜度检测调试台")]
[assembly: AssemblyDescription("基于多传感器融合与温度调制的典型食物新鲜度端侧判别系统 - 单文件调试上位机")]
[assembly: AssemblyProduct("食物新鲜度检测调试台")]
[assembly: AssemblyCompany("OlfactionLab")]
[assembly: AssemblyVersion("1.3.0.0")]
[assembly: AssemblyFileVersion("1.3.0.0")]

internal static class Program
{
    private const string AppVersion = "1.3.0";
    private const string PayloadResource = "payload.zip";

    [STAThread]
    private static void Main(string[] args)
    {
        try
        {
            string installRoot = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "OlfactionLab",
                "OlfactionBleDebug",
                AppVersion + "-" + GetPayloadId());
            string appPath = Path.Combine(installRoot, "OlfactionBleDebug.exe");

            if (!File.Exists(appPath))
                ExtractPayload(installRoot);

            var startInfo = new ProcessStartInfo(appPath)
            {
                WorkingDirectory = installRoot,
                UseShellExecute = true,
                Arguments = BuildArguments(args)
            };
            Process.Start(startInfo);
        }
        catch (Exception ex)
        {
            MessageBox.Show(
                "程序启动失败：\r\n" + ex.Message,
                "食物新鲜度检测调试台",
                MessageBoxButtons.OK,
                MessageBoxIcon.Error);
        }
    }

    private static string GetPayloadId()
    {
        using (Stream payload = Assembly.GetExecutingAssembly().GetManifestResourceStream(PayloadResource))
        {
            if (payload == null)
                throw new InvalidOperationException("内置程序数据不存在。");

            using (SHA256 sha = SHA256.Create())
            {
                byte[] hash = sha.ComputeHash(payload);
                var builder = new StringBuilder(16);
                for (int i = 0; i < 8; i++)
                    builder.Append(hash[i].ToString("x2"));
                return builder.ToString();
            }
        }
    }

    private static void ExtractPayload(string installRoot)
    {
        string parent = Path.GetDirectoryName(installRoot);
        if (String.IsNullOrEmpty(parent))
            throw new InvalidOperationException("无法确定程序缓存目录。");

        Directory.CreateDirectory(parent);
        string tempRoot = parent + ".extract-" + Guid.NewGuid().ToString("N");
        Directory.CreateDirectory(tempRoot);

        try
        {
            using (Stream payload = Assembly.GetExecutingAssembly().GetManifestResourceStream(PayloadResource))
            {
                if (payload == null)
                    throw new InvalidOperationException("内置程序数据不存在。");

                using (var archive = new ZipArchive(payload, ZipArchiveMode.Read))
                {
                    foreach (ZipArchiveEntry entry in archive.Entries)
                    {
                        string relative = entry.FullName.Replace('/', Path.DirectorySeparatorChar);
                        string destination = Path.GetFullPath(Path.Combine(tempRoot, relative));
                        string tempRootFull = Path.GetFullPath(tempRoot) + Path.DirectorySeparatorChar;

                        if (!destination.StartsWith(tempRootFull, StringComparison.OrdinalIgnoreCase))
                            throw new InvalidDataException("内置数据路径无效。");

                        if (String.IsNullOrEmpty(entry.Name))
                        {
                            Directory.CreateDirectory(destination);
                            continue;
                        }

                        string directory = Path.GetDirectoryName(destination);
                        if (!String.IsNullOrEmpty(directory))
                            Directory.CreateDirectory(directory);

                        entry.ExtractToFile(destination, true);
                    }
                }
            }

            if (Directory.Exists(installRoot))
                Directory.Delete(installRoot, true);
            Directory.Move(tempRoot, installRoot);
        }
        catch
        {
            if (Directory.Exists(tempRoot))
                Directory.Delete(tempRoot, true);
            throw;
        }
    }

    private static string BuildArguments(string[] args)
    {
        if (args == null || args.Length == 0)
            return String.Empty;

        var builder = new StringBuilder();
        foreach (string arg in args)
        {
            if (builder.Length > 0)
                builder.Append(' ');
            builder.Append('"');
            builder.Append(arg.Replace("\"", "\\\""));
            builder.Append('"');
        }
        return builder.ToString();
    }
}

