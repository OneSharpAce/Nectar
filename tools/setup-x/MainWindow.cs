// Nectar Setup's window, one page: the game, where you play, the extras,
// one Convert and Install, Advanced and Logs in a menu bar (on a Mac, the
// screen's own menu bar). Laid out by Avalonia's panels, so it fits each
// system's text.
using System;
using System.Reflection;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Imaging;

namespace NectarSetup
{
    partial class MainWindow : Window
    {
        const double W = 620;

        // 1. Your game
        public TextBlock GameBox;
        public FlatButton FindGame;
        public TextBlock GameNote;
        // 2. Where you play
        public Segment ToAzahar, ToSd, ToWifi;
        public TextBox WhereBox;   // (typed in for the Wi-Fi address)
        public Border WhereFrame;
        public FlatButton WherePick;
        public TextBlock WhereNote;
        public CheckBox CiaBox;
        // 3. Extras
        public CheckBox SaveBox, ArtBox, ModBox;
        public TextBlock SaveNote, ArtNote, ModNote;
        public FlatButton ModDownload, ModPick;
        // The one button and the progress
        public FlatButton Make;
        public TextBlock Status, Details;
        public HoneyBar Bar;
        public TextBox Log;
        // The menu bar
        public Menu MenuBar;
        public MenuItem ManualMake, CleanInstallItem, OpenFolderItem, DeleteCacheItem, ViewLogItem, OpenLogsItem;
        // The warning over the cards (the folder is in OneDrive or can't be written)
        public Border Warn;
        public TextBlock WarnText;
        public FlatButton WarnButton;

        public MainWindow() : this(false) { }

        // live: the real setup; else a mock, filled by Mock.Fill and drawn.
        public MainWindow(bool live)
        {
            Title = "Nectar Setup";
            Width = W;
            SizeToContent = SizeToContent.Height;
            Background = Look.B(Look.Page);
            FontFamily = Look.Font;
            FontSize = Look.Body;
            Foreground = Look.B(Look.Text);
            Bitmap icon;
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("icon.png")) icon = new Bitmap(s);
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("icon.png")) Icon = new WindowIcon(s);

            // The menu bar: Advanced and Logs.
            ManualMake = new MenuItem { Header = "Convert files for manual installation" };
            CleanInstallItem = new MenuItem { Header = "Clean install (send everything again)" };
            OpenFolderItem = new MenuItem { Header = "Open the 3ds folder" };
            DeleteCacheItem = new MenuItem { Header = "Delete the cache when done", ToggleType = MenuItemToggleType.CheckBox };
            ViewLogItem = new MenuItem { Header = "View latest log" };
            OpenLogsItem = new MenuItem { Header = "Open log folder" };
            MenuBar = new Menu { Background = Look.B(Look.Page), Padding = new Thickness(6, 0) };
            MenuBar.Items.Add(new MenuItem { Header = "Advanced", ItemsSource = new[] { ManualMake, CleanInstallItem, OpenFolderItem, DeleteCacheItem } });
            MenuBar.Items.Add(new MenuItem { Header = "Logs", ItemsSource = new[] { ViewLogItem, OpenLogsItem } });

            var page = new StackPanel();
            page.Children.Add(new Header(icon));
            var cards = new StackPanel { Margin = new Thickness(16, 16, 16, 12), Spacing = 12 };
            page.Children.Add(cards);

            // The warning (hidden until needed).
            WarnText = new TextBlock { TextWrapping = TextWrapping.Wrap, Foreground = Look.B(Color.FromRgb(0x8A, 0x4B, 0x00)) };
            WarnButton = new FlatButton("") { HorizontalAlignment = HorizontalAlignment.Stretch, Margin = new Thickness(0, 10, 0, 0) };
            var warnBody = new StackPanel();
            warnBody.Children.Add(WarnText);
            warnBody.Children.Add(WarnButton);
            Warn = new Border
            {
                Background = Look.B(Color.FromRgb(0xFF, 0xF4, 0xE0)), BorderBrush = Look.B(Color.FromRgb(0xE0, 0x8A, 0x1E)),
                BorderThickness = new Thickness(1.5), CornerRadius = new CornerRadius(10), Padding = new Thickness(16, 12), IsVisible = false, Child = warnBody,
            };
            cards.Children.Add(Warn);

            // ---- 1. Your game ----
            var game = new Card(1, "Your game");
            FindGame = new FlatButton("Find HuniePop...");
            GameBox = new TextBlock { VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis, Foreground = Look.B(Look.Text) };
            game.Body.Children.Add(FieldRow(GameBox, FindGame, out _));
            game.Body.Children.Add(GameNote = Note("", 6));
            cards.Children.Add(game);

            // ---- 2. Where you play ----
            var put = new Card(2, "Where do you play?");
            ToAzahar = new Segment("Azahar (emulator)") { IsChecked = true };
            ToSd = new Segment("3DS (SD card)");
            ToWifi = new Segment("3DS (Wi-Fi, ftpd)");
            var tabs = new UniformGrid { Columns = 3, Margin = new Thickness(0, 0, 0, 12) };
            tabs.Children.Add(ToAzahar);
            tabs.Children.Add(ToSd);
            tabs.Children.Add(ToWifi);
            ToSd.Margin = new Thickness(-1, 0, 0, 0);
            ToWifi.Margin = new Thickness(-1, 0, 0, 0);
            put.Body.Children.Add(tabs);
            WherePick = new FlatButton("Find Azahar...");
            WhereBox = new TextBox
            {
                IsReadOnly = true, BorderThickness = new Thickness(0), Background = Brushes.Transparent, Padding = new Thickness(0),
                VerticalContentAlignment = VerticalAlignment.Center, Foreground = Look.B(Look.Text), MinHeight = 0,
            };
            // (Fluent's own focus and hover colours off: the frame is the box.)
            foreach (string k in new[] { "TextControlBackgroundFocused", "TextControlBackgroundPointerOver", "TextControlBorderBrushFocused", "TextControlBorderBrushPointerOver" })
                WhereBox.Resources[k] = Brushes.Transparent;
            put.Body.Children.Add(FieldRow(WhereBox, WherePick, out WhereFrame));
            put.Body.Children.Add(WhereNote = Note("", 6));
            put.Body.Children.Add(CiaBox = Check("Also install Nectar.cia (adds it to Azahar's game list)", 4));
            cards.Children.Add(put);

            // ---- 3. Extras ----
            var extras = new Card(3, "Extras");
            extras.Body.Children.Add(SaveBox = Check("Copy my PC save to the 3DS", 0));
            extras.Body.Children.Add(SaveNote = Note("It replaces the save Nectar has there. Leave this off to keep a save you made on the 3DS.", 0, 28));
            extras.Body.Children.Add(ArtBox = Check("Add the 10th anniversary art by Ninamo and Kopianget (3 pictures)", 10));
            extras.Body.Children.Add(ArtNote = Note("Downloaded from the HuniePop wiki and HuniePot's Google Drive.", 0, 28));
            extras.Body.Children.Add(ModBox = Check("Add the \"Nude During Sex (Enhanced Art)\" mod by Zoiney (about 73 MB)", 10));
            var modRow = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(28, 6, 0, 0) };
            modRow.Children.Add(ModDownload = new FlatButton("Download from mega.nz"));
            modRow.Children.Add(ModPick = new FlatButton("Pick the file..."));
            extras.Body.Children.Add(modRow);
            extras.Body.Children.Add(ModNote = Note("", 6, 28));
            cards.Children.Add(extras);

            // ---- The one button ----
            Make = new FlatButton("Convert and Install", true) { Height = 44, HorizontalAlignment = HorizontalAlignment.Stretch, Margin = new Thickness(0, 2, 0, 0) };
            cards.Children.Add(Make);

            // ---- The progress ----
            Status = new TextBlock { TextTrimming = TextTrimming.CharacterEllipsis };
            Details = new TextBlock { Text = "Show details", Foreground = Look.B(Look.Plum), Cursor = new Cursor(StandardCursorType.Hand), HorizontalAlignment = HorizontalAlignment.Right };
            var statusRow = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), Margin = new Thickness(2, 2, 0, 0) };
            statusRow.Children.Add(Status);
            Grid.SetColumn(Details, 1);
            statusRow.Children.Add(Details);
            cards.Children.Add(statusRow);
            Bar = new HoneyBar { Margin = new Thickness(0, -4, 0, 0) };
            cards.Children.Add(Bar);
            Log = new TextBox
            {
                Height = 110, IsReadOnly = true, AcceptsReturn = true, TextWrapping = TextWrapping.NoWrap, IsVisible = false,
                FontFamily = new FontFamily("Cascadia Mono, Consolas, Menlo, DejaVu Sans Mono, monospace"), FontSize = 12,
                Background = Brushes.White, BorderBrush = Look.B(Look.CardEdge), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(0),
            };
            cards.Children.Add(Log);
            Details.PointerPressed += (s, e) => ShowDetails(!Log.IsVisible);

            // At the start the art and the CIA are ticked, the save and the mod not.
            ArtBox.IsChecked = true;
            CiaBox.IsChecked = true;

            var all = new DockPanel();
            DockPanel.SetDock(MenuBar, Dock.Top);
            all.Children.Add(MenuBar);
            all.Children.Add(new ScrollViewer { Content = page, HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled });
            Content = all;
            // On a Mac, Advanced and Logs are in the screen's menu bar.
            if (OperatingSystem.IsMacOS())
            {
                MenuBar.IsVisible = false;
                var bar = new NativeMenu();
                foreach (MenuItem top in MenuBar.Items)
                {
                    var menu = new NativeMenu();
                    foreach (MenuItem item in (MenuItem[])top.ItemsSource)
                    {
                        var n = new NativeMenuItem((string)item.Header) { ToggleType = item.ToggleType == MenuItemToggleType.CheckBox ? NativeMenuItemToggleType.CheckBox : NativeMenuItemToggleType.None };
                        n.Click += (s, e) => item.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(MenuItem.ClickEvent));
                        item.PropertyChanged += (s, e) =>
                        {
                            if (e.Property == MenuItem.IsCheckedProperty) n.IsChecked = item.IsChecked;
                            if (e.Property == IsEnabledProperty) n.IsEnabled = item.IsEnabled;
                        };
                        menu.Items.Add(n);
                    }
                    bar.Items.Add(new NativeMenuItem((string)top.Header) { Menu = menu });
                }
                NativeMenu.SetMenu(this, bar);
            }
            if (live) Wire();
        }

        public void ShowDetails(bool on)
        {
            Log.IsVisible = on;
            Details.Text = on ? "Hide details" : "Show details";
        }

        public void ShowWarning(string text, string button)
        {
            Warn.IsVisible = text != null;
            WarnText.Text = text ?? "";
            WarnButton.Content = button ?? "";
            WarnButton.IsVisible = button != null;
        }

        // A path (or the Wi-Fi address) in a box as tall as the button beside it.
        static Grid FieldRow(Control box, FlatButton button, out Border frame)
        {
            frame = new Border { Background = Look.B(Look.Field), BorderBrush = Look.B(Look.CardEdge), BorderThickness = new Thickness(1), Padding = new Thickness(8, 0), Height = 30, Child = box };
            var row = new Grid { ColumnDefinitions = new ColumnDefinitions("*,12,Auto") };
            row.Children.Add(frame);
            Grid.SetColumn(button, 2);
            button.MinWidth = 136;
            row.Children.Add(button);
            return row;
        }

        static TextBlock Note(string text, double top, double left = 0) =>
            new TextBlock { Text = text, FontSize = Look.Small, Foreground = Look.B(Look.Muted), TextWrapping = TextWrapping.Wrap, Margin = new Thickness(left, top, 0, 0) };

        static CheckBox Check(string text, double top) =>
            new CheckBox { Content = text, Foreground = Look.B(Look.Text), Margin = new Thickness(0, top, 0, 0), Cursor = new Cursor(StandardCursorType.Hand) };
    }
}
