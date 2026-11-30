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

internal static class BuildInfo {
    public const string Version = "1.0.0";
    public const string Repository = "sameepgoyal98-dev/Book-Nook";
}

internal static class Launcher {
    private static readonly string Root = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "BookNook", "releases");
    private static Version BundledVersion { get { return new Version(BuildInfo.Version); } }

    private static string AppPath(Version version) {
        return Path.Combine(Root, version.ToString(), "BookNookReader.exe");
    }

    private static void Install(Version version, Stream source, string expectedDigest) {
        string destination = AppPath(version);
        if (File.Exists(destination)) return;

        Directory.CreateDirectory(Path.GetDirectoryName(destination));
        string temporary = destination + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try {
            using (FileStream output = File.Create(temporary)) source.CopyTo(output);
            if (expectedDigest != null) {
                using (SHA256 sha = SHA256.Create())
                using (FileStream input = File.OpenRead(temporary)) {
                    string actual = "sha256:" + BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "");
                    if (!actual.Equals(expectedDigest, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException("The Book Nook update checksum did not match.");
                }
            }
            if (!File.Exists(destination)) File.Move(temporary, destination);
        }
        finally {
            if (File.Exists(temporary)) File.Delete(temporary);
        }
    }

    private static void CheckForUpdate(Version current) {
        using (WebClient client = new WebClient()) {
            client.Headers["User-Agent"] = "BookNook";
            string endpoint = "https://api.github.com/repos/" + BuildInfo.Repository + "/releases/latest";
            Dictionary<string, object> release =
                new JavaScriptSerializer().Deserialize<Dictionary<string, object>>(client.DownloadString(endpoint));
            string tag = ((string)release["tag_name"]).TrimStart('v', 'V');
            Version latest;
            if (!Version.TryParse(tag, out latest) || latest <= current) return;

            object[] assets = (object[])release["assets"];
            foreach (object value in assets) {
                Dictionary<string, object> asset = (Dictionary<string, object>)value;
                if (!String.Equals((string)asset["name"], "BookNookReader.exe", StringComparison.Ordinal)) continue;

                string digest = asset["digest"] as string;
                if (String.IsNullOrEmpty(digest) || !digest.StartsWith("sha256:", StringComparison.OrdinalIgnoreCase)) return;
                string url = "https://github.com/" + BuildInfo.Repository + "/releases/download/v" + latest +
                    "/BookNookReader.exe";
                using (Stream download = client.OpenRead(url)) Install(latest, download, digest);
                return;
            }
        }
    }

    [STAThread]
    private static void Main() {
        try {
            Directory.CreateDirectory(Root);
            Version current = BundledVersion;
            using (Mutex mutex = new Mutex(false, "Local\\BookNookUpdateLock")) {
                try { mutex.WaitOne(); } catch (AbandonedMutexException) { }
                try {
                    using (Stream bundled = Assembly.GetExecutingAssembly().GetManifestResourceStream("reader"))
                        Install(BundledVersion, bundled, null);

                    foreach (string directory in Directory.GetDirectories(Root)) {
                        Version installed;
                        if (Version.TryParse(Path.GetFileName(directory), out installed) &&
                            installed > current && File.Exists(AppPath(installed))) current = installed;
                    }
                }
                finally { mutex.ReleaseMutex(); }
            }

            Process.Start(new ProcessStartInfo {
                FileName = AppPath(current),
                WorkingDirectory = Path.GetDirectoryName(AppPath(current)),
                UseShellExecute = true
            });

            try {
                ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
                CheckForUpdate(current);
            }
            catch (Exception error) { Trace.WriteLine(error.Message); }
        }
        catch (Exception error) { MessageBox.Show(error.Message, "Book Nook"); }
    }
}
