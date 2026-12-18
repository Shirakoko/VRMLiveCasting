param([Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{32}$')][string]$Token,[switch]$Large)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Windows.Forms,System.Windows.Forms.Primitives,System.Drawing,System.Drawing.Common,System.Drawing.Primitives,System.ComponentModel.Primitives -TypeDefinition @'
using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Windows.Forms;

public sealed class CaptureFixtureForm : Form
{
    private int tick;
    private readonly Timer timer = new Timer { Interval = 33 };
    public CaptureFixtureForm()
    {
        DoubleBuffered = true;
        timer.Tick += (sender, args) => { ++tick; Invalidate(new Rectangle(8, 8, 24, 24)); };
        timer.Start();
    }
    protected override bool ShowWithoutActivation { get { return true; } }
    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr hwnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
    protected override void OnShown(EventArgs args)
    {
        base.OnShown(args);
        SetWindowPos(Handle, (IntPtr)1, 0, 0, 0, 0, 0x13); // bottom, no activation/move/resize
    }
    protected override void WndProc(ref Message msg)
    {
        if (msg.Msg == 0x8001) BackColor = Color.Yellow;
        base.WndProc(ref msg);
    }
    protected override void OnPaint(PaintEventArgs args)
    {
        base.OnPaint(args);
        args.Graphics.FillRectangle((tick % 2 == 0) ? Brushes.White : Brushes.Black, 8, 8, 24, 24);
    }
    protected override void Dispose(bool disposing)
    {
        if (disposing) timer.Dispose();
        base.Dispose(disposing);
    }
}
'@
$size=if ($Large) { [Drawing.Size]::new(1920,1080) } else { [Drawing.Size]::new(480,320) }
$primary=[CaptureFixtureForm]::new()
$secondary=[CaptureFixtureForm]::new()
$primary.Text="VLC-Capture-$Token-A"
$secondary.Text="VLC-Capture-$Token-B"
$primary.BackColor=[Drawing.Color]::Red
$secondary.BackColor=[Drawing.Color]::Blue
foreach ($form in $primary,$secondary) {
    $form.FormBorderStyle=[Windows.Forms.FormBorderStyle]::None
    $form.StartPosition=[Windows.Forms.FormStartPosition]::Manual
    $form.ClientSize=$size
}
$primary.Location=[Drawing.Point]::new(10,40)
$secondary.Location=[Drawing.Point]::new(600,80)
$primary.Show()
$extra = foreach ($suffix in 'C','D','E') {
    $form=[CaptureFixtureForm]::new()
    $form.Text="VLC-Capture-$Token-$suffix"
    $form.FormBorderStyle=[Windows.Forms.FormBorderStyle]::None
    $form.StartPosition=[Windows.Forms.FormStartPosition]::Manual
    $form.ClientSize=[Drawing.Size]::new(320,240)
    $form.Location=[Drawing.Point]::new(80+120*([int][char]$suffix-[int][char]'C'),380)
    $form.BackColor=[Drawing.Color]::Magenta
    $form.Show()
    $form
}
[Windows.Forms.Application]::Run($secondary)
$primary.Dispose()
$secondary.Dispose()
foreach ($form in $extra) { $form.Dispose() }
