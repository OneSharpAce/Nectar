// What Windows Forms gave the setup for free, the same on every system:
// message boxes (OK, or OK and Cancel), file and folder pickers, and
// opening a folder, a file or a link in the system's own program.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Platform.Storage;

namespace NectarSetup
{
    static class Ui
    {
        // A box over the window: its text and OK (and Cancel). True for OK.
        public static async Task<bool> Ask(Window owner, string text, string title, bool cancel = true, bool warning = false)
        {
            var box = new Window
            {
                Title = title, Width = 460, SizeToContent = SizeToContent.Height, CanResize = false,
                WindowStartupLocation = WindowStartupLocation.CenterOwner, Background = Look.B(Look.Page),
                FontFamily = Look.Font, FontSize = Look.Body, Foreground = Look.B(Look.Text), ShowInTaskbar = false,
            };
            bool ok = false;
            var okButton = new FlatButton("OK", true) { MinWidth = 96 };
            okButton.Click += (s, e) => { ok = true; box.Close(); };
            var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 16, 0, 0) };
            buttons.Children.Add(okButton);
            if (cancel)
            {
                var cancelButton = new FlatButton("Cancel") { MinWidth = 96 };
                cancelButton.Click += (s, e) => box.Close();
                buttons.Children.Add(cancelButton);
            }
            var body = new StackPanel { Margin = new Thickness(20) };
            body.Children.Add(new SelectableTextBlock { Text = (warning ? "⚠  " : "") + text, TextWrapping = TextWrapping.Wrap });
            body.Children.Add(buttons);
            box.Content = body;
            box.Opened += (s, e) => okButton.Focus();
            box.KeyDown += (s, e) => { if (e.Key == Avalonia.Input.Key.Escape) box.Close(); };
            await box.ShowDialog(owner);
            return ok;
        }

        public static Task Tell(Window owner, string text) => Ask(owner, text, "Nectar Setup", cancel: false);

        // A file picked: null when none. patterns: e.g. "*.exe".
        public static async Task<string> PickFile(Window owner, string title, string what, IEnumerable<string> patterns, string startIn = null)
        {
            var sp = owner.StorageProvider;
            var options = new FilePickerOpenOptions { Title = title, AllowMultiple = false };
            var types = new List<FilePickerFileType>();
            if (patterns != null) types.Add(new FilePickerFileType(what) { Patterns = patterns.ToList() });
            types.Add(FilePickerFileTypes.All);
            options.FileTypeFilter = types;
            if (startIn != null) options.SuggestedStartLocation = await sp.TryGetFolderFromPathAsync(startIn);
            var files = await sp.OpenFilePickerAsync(options);
            return files.Count > 0 ? files[0].TryGetLocalPath() : null;
        }

        public static async Task<string> PickFolder(Window owner, string title, string startIn = null)
        {
            var sp = owner.StorageProvider;
            var options = new FolderPickerOpenOptions { Title = title, AllowMultiple = false };
            if (startIn != null) options.SuggestedStartLocation = await sp.TryGetFolderFromPathAsync(startIn);
            var folders = await sp.OpenFolderPickerAsync(options);
            return folders.Count > 0 ? folders[0].TryGetLocalPath() : null;
        }

        // A folder, a file or a link opened in the system's own program
        // (Explorer and the file's program on Windows, open on a Mac,
        // xdg-open on Linux). False when it couldn't be.
        public static bool Open(string target)
        {
            try
            {
                if (OperatingSystem.IsWindows())
                    Process.Start(new ProcessStartInfo(target) { UseShellExecute = true });
                else
                {
                    var psi = new ProcessStartInfo(OperatingSystem.IsMacOS() ? "open" : "xdg-open") { UseShellExecute = false };
                    psi.ArgumentList.Add(target);
                    Process.Start(psi);
                }
                return true;
            }
            catch (Exception) { return false; }
        }

        // A two-state box's tick (Avalonia's can be "unknown": never here).
        public static bool On(this ToggleButton t) => t.IsChecked == true;
    }
}
