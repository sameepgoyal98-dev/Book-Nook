using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Reflection;
using System.Security.Cryptography;
using System.Threading;
using System.Web.Script.Serialization;
using System.Windows.Forms;

class Launcher {
    static readonly string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "BookNook", "releases");
    static readonly Version bundled = new Version(BuildInfo.Version);
    static string App(Version v) { return Path.Combine(root, v.ToString(), "BookNookReader.exe"); }

    static void Install(Version v, Stream bytes, string digest) {
        string path = App(v);
        if (File.Exists(path)) return;
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        string temp = path + "." + Guid.NewGuid() + ".tmp";
        try {
            using (var output = File.Create(temp)) bytes.CopyTo(output);
            if (digest != null) {
                using (var sha = SHA256.Create())
                using (var input = File.OpenRead(temp)) {
                    string actual = "sha256:" + BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "");
                    if (!actual.Equals(digest, StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Update checksum mismatch.");
                }
            }
            if (!File.Exists(path)) File.Move(temp, path);
        } finally { if (File.Exists(temp)) File.Delete(temp); }
    }

    static void Fetch(Version current) {
        using (var client = new WebClient()) {
            client.Headers["User-Agent"] = "BookNook";
            string json = client.DownloadString("https://api.github.com/repos/" + BuildInfo.Repo + "/releases/latest");
            var data = new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(json);
            string tag = (string)data["tag_name"];
            Version next;
            if (!tag.StartsWith("v") || !Version.TryParse(tag.Substring(1), out next) || next <= current) return;
            foreach (Dictionary<string,object> asset in (System.Collections.IEnumerable)data["assets"]) {
                if (!Equals(asset["name"], "BookNookReader.exe")) continue;
                string digest = asset["digest"] as string;
                if (digest == null || !digest.StartsWith("sha256:") || digest.Length != 71) return;
                string url = "https://github.com/" + BuildInfo.Repo + "/releases/download/" + Uri.EscapeDataString(tag) + "/BookNookReader.exe";
                using (var input = client.OpenRead(url)) Install(next, input, digest);
                return;
            }
        }
    }

    [STAThread] static void Main() {
        try {
            Directory.CreateDirectory(root);
            Version current = bundled;
            using (var mutex = new Mutex(false, "Local\\BookNookLaunchLock")) {
                try { mutex.WaitOne(); } catch (AbandonedMutexException) { }
                try {
                    using (var input = Assembly.GetExecutingAssembly().GetManifestResourceStream("reader")) Install(bundled, input, null);
                    foreach (string dir in Directory.GetDirectories(root)) {
                        Version candidate;
                        if (Version.TryParse(Path.GetFileName(dir), out candidate) && candidate > current && File.Exists(App(candidate))) current = candidate;
                    }
                } finally { mutex.ReleaseMutex(); }
            }
            Process.Start(App(current));
            try { ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12; Fetch(current); }
            catch (Exception error) { Trace.WriteLine(error.Message); }
        } catch (Exception error) { MessageBox.Show(error.Message, "Book Nook"); }
    }
}
