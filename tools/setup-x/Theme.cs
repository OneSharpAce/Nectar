// The setup window's look: the banner's plum and honey, white cards on a
// pale plum page (the same colours as the Windows Forms setup), and its
// own drawn pieces: the header, the cards, the flat buttons, the joined
// tabs and the honey progress bar. Inter is the text everywhere, so the
// window looks the same on Windows, Linux and Mac.
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Imaging;

namespace NectarSetup
{
    static class Look
    {
        public static readonly Color Page = Color.FromRgb(0xF6, 0xF1, 0xF5);
        public static readonly Color Card = Colors.White;
        public static readonly Color CardEdge = Color.FromRgb(0xE6, 0xDA, 0xE3);
        public static readonly Color Plum = Color.FromRgb(0x5A, 0x16, 0x4C);
        public static readonly Color PlumDark = Color.FromRgb(0x33, 0x0B, 0x2B);
        public static readonly Color Honey = Color.FromRgb(0xF2, 0xA2, 0x2C);
        public static readonly Color HoneyLight = Color.FromRgb(0xFF, 0xD7, 0x7A);
        public static readonly Color Text = Color.FromRgb(0x2B, 0x22, 0x29);
        public static readonly Color Muted = Color.FromRgb(0x7A, 0x6E, 0x77);
        public static readonly Color Good = Color.FromRgb(0x2E, 0x8B, 0x57);
        public static readonly Color Bad = Color.FromRgb(0xB0, 0x24, 0x2E);
        public static readonly Color Field = Color.FromRgb(0xFA, 0xF7, 0xF9);
        public static readonly Color Disabled = Color.FromRgb(0xE8, 0xE2, 0xE6);

        public static readonly FontFamily Font = new FontFamily("fonts:Inter#Inter");
        public const double Body = 13, Small = 12, Heading = 15, Title = 24;

        public static IBrush B(Color c) => new SolidColorBrush(c);
    }

    // The header: the banner's plum with the honey heart and the title.
    class Header : Control
    {
        readonly Bitmap icon;
        public Header(Bitmap icon)
        {
            this.icon = icon;
            Height = 88;
            // The heart scaled down smoothly (the default filter leaves its edge ragged).
            RenderOptions.SetBitmapInterpolationMode(this, BitmapInterpolationMode.HighQuality);
        }

        public override void Render(DrawingContext g)
        {
            var band = new Rect(Bounds.Size);
            g.FillRectangle(new LinearGradientBrush
            {
                StartPoint = new RelativePoint(0, 0, RelativeUnit.Relative),
                EndPoint = new RelativePoint(1, 0, RelativeUnit.Relative),
                GradientStops = { new GradientStop(Look.Plum, 0), new GradientStop(Look.PlumDark, 1) },
            }, band);
            g.DrawLine(new Pen(Look.B(Look.Honey), 2), new Point(0, band.Height - 1), new Point(band.Width, band.Height - 1));
            g.DrawImage(icon, new Rect(14, 8, 72, 72));
            var title = new FormattedText("Nectar Setup", System.Globalization.CultureInfo.InvariantCulture, FlowDirection.LeftToRight,
                new Typeface(Look.Font, FontStyle.Normal, FontWeight.SemiBold), Look.Title, Look.B(Look.HoneyLight));
            g.DrawText(title, new Point(88, 10));
            var sub = new FormattedText("Makes the 3DS files from your own copy of HuniePop.\nNo files or assets from HuniePop come with Nectar.",
                System.Globalization.CultureInfo.InvariantCulture, FlowDirection.LeftToRight, new Typeface(Look.Font), Look.Small,
                Look.B(Color.FromRgb(0xF3, 0xDF, 0xEC))) { MaxTextWidth = band.Width - 105 };
            g.DrawText(sub, new Point(91, 48));
        }
    }

    // A white card with a numbered heading over its content.
    class Card : Border
    {
        public readonly StackPanel Body = new StackPanel { Spacing = 0 };

        public Card(int number, string heading)
        {
            Background = Look.B(Look.Card);
            BorderBrush = Look.B(Look.CardEdge);
            BorderThickness = new Thickness(1);
            CornerRadius = new CornerRadius(10);
            Padding = new Thickness(20, 16, 20, 16);
            var number_ = new Border
            {
                Width = 24, Height = 24, CornerRadius = new CornerRadius(12), Background = Look.B(Look.Honey),
                Child = new TextBlock { Text = number.ToString(), FontFamily = Look.Font, FontWeight = FontWeight.SemiBold, FontSize = Look.Body,
                                        Foreground = Look.B(Look.PlumDark), HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center },
            };
            var title = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Margin = new Thickness(-2, 0, 0, 12) };
            title.Children.Add(number_);
            title.Children.Add(new TextBlock { Text = heading, FontFamily = Look.Font, FontWeight = FontWeight.SemiBold, FontSize = Look.Heading,
                                               Foreground = Look.B(Look.Plum), VerticalAlignment = VerticalAlignment.Center });
            var all = new StackPanel();
            all.Children.Add(title);
            all.Children.Add(Body);
            Child = all;
        }
    }

    // A flat button: plum (the main action), or outlined.
    class FlatButton : Button
    {
        public readonly bool Primary;

        public FlatButton(string text, bool primary = false)
        {
            Primary = primary;
            Content = text;
            FontFamily = Look.Font;
            FontWeight = FontWeight.SemiBold;
            FontSize = Look.Body;
            CornerRadius = new CornerRadius(0);
            HorizontalContentAlignment = HorizontalAlignment.Center;
            VerticalContentAlignment = VerticalAlignment.Center;
            Padding = new Thickness(12, 0);
            Height = 30;
            Restyle();
        }

        public void Restyle()
        {
            BorderThickness = new Thickness(Primary ? 0 : 1);
            BorderBrush = Look.B(Look.CardEdge);
            Background = Look.B(!IsEnabled ? Look.Disabled : Primary ? Look.Plum : Colors.White);
            Foreground = Look.B(!IsEnabled ? Look.Muted : Primary ? Colors.White : Look.Plum);
        }

        protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
        {
            base.OnPropertyChanged(change);
            if (change.Property == IsEnabledProperty) Restyle();
        }
    }

    // One of a row of choices drawn as joined tabs (where the files go).
    class Segment : ToggleButton
    {
        public Segment(string text)
        {
            Content = text;
            FontFamily = Look.Font;
            FontWeight = FontWeight.SemiBold;
            FontSize = Look.Body;
            CornerRadius = new CornerRadius(0);
            BorderThickness = new Thickness(1);
            BorderBrush = Look.B(Look.CardEdge);
            HorizontalAlignment = HorizontalAlignment.Stretch;
            HorizontalContentAlignment = HorizontalAlignment.Center;
            VerticalContentAlignment = VerticalAlignment.Center;
            Height = 32;
            Restyle();
        }

        public void Restyle()
        {
            Background = Look.B(IsChecked == true ? Look.Plum : Colors.White);
            Foreground = Look.B(IsChecked == true ? Colors.White : Look.Plum);
        }

        protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
        {
            base.OnPropertyChanged(change);
            if (change.Property == IsCheckedProperty) Restyle();
        }
    }

    // A thin rounded bar in honey on a pale track.
    class HoneyBar : Control
    {
        double value;
        public double Value { get => value; set { this.value = System.Math.Clamp(value, 0, 1); InvalidateVisual(); } }
        public HoneyBar() { Height = 10; }

        public override void Render(DrawingContext g)
        {
            var r = new Rect(Bounds.Size);
            g.DrawRectangle(Look.B(Color.FromRgb(0xEA, 0xDE, 0xE6)), null, r, r.Height / 2, r.Height / 2);
            double w = r.Width * value;
            if (w >= r.Height)
                g.DrawRectangle(new LinearGradientBrush
                {
                    StartPoint = new RelativePoint(0, 0, RelativeUnit.Relative),
                    EndPoint = new RelativePoint(1, 0, RelativeUnit.Relative),
                    GradientStops = { new GradientStop(Look.HoneyLight, 0), new GradientStop(Look.Honey, 1) },
                }, null, new Rect(0, 0, w, r.Height), r.Height / 2, r.Height / 2);
        }
    }
}
