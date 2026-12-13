using Newtonsoft.Json.Linq;
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Linq;
using System.Net.Http;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace CFS_RFID
{
    public class SpoolmanItem
    {
        public int Id { get; set; }
        public string Vendor { get; set; }
        public string Material { get; set; }
        public string FilamentName { get; set; }
        public string ColorHex { get; set; }
        public double InitialWeight { get; set; }
        public double RemainingWeight { get; set; }
        public string CrealityDbId { get; set; } public string LotNr { get; set; }
        public string DisplayText => $"#{Id} {Vendor} - {FilamentName} ({Material}) #{ColorHex} ({Math.Round(RemainingWeight)}g)" + (string.IsNullOrEmpty(CrealityDbId) ? "" : $" [ID:{CrealityDbId}]");
    }

    public class SpoolmanPickerForm : Form
    {
        private readonly string _host;
        private readonly int _port;
        private TextBox _txtSearch = new TextBox { Location = new Point(14, 14), Size = new Size(465, 24) };
        private Panel _swatch = new Panel { Location = new Point(488, 13), Size = new Size(42, 25), BorderStyle = BorderStyle.FixedSingle, BackColor = Color.White };
        private ListBox _list = new ListBox { Location = new Point(14, 46), Size = new Size(516, 260), Font = new Font("Consolas", 9.5F), DrawMode = DrawMode.OwnerDrawFixed, ItemHeight = 24 };
        private Label _status = new Label { Location = new Point(14, 318), Size = new Size(320, 22), Text = "Loading Spoolman spools..." };
        private Button _btnOk = new Button { Text = "Apply Spool", Location = new Point(350, 314), Size = new Size(92, 28), Enabled = false };
        private Button _btnCancel = new Button { Text = "Cancel", Location = new Point(450, 314), Size = new Size(80, 28) };
        private List<SpoolmanItem> _all = new List<SpoolmanItem>();
        public SpoolmanItem SelectedSpool { get; private set; }

        public SpoolmanPickerForm(string host, int port, string initialFilter = "")
        {
            _host = (host ?? "").Trim(); _port = port > 0 ? port : 7912;
            Text = "Load Spool from Spoolman"; Size = new Size(558, 390); StartPosition = FormStartPosition.CenterParent; FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = false; MinimizeBox = false;
            _txtSearch.Text = initialFilter ?? ""; _txtSearch.TextChanged += (s, e) => Filter();
            _list.DrawItem += (s, e) => {
                if (e.Index < 0) return; e.DrawBackground();
                var it = (SpoolmanItem)_list.Items[e.Index];
                Color c = Color.Gray; try { c = ColorTranslator.FromHtml("#" + it.ColorHex); } catch { }
                using (var b = new SolidBrush(c)) e.Graphics.FillRectangle(b, e.Bounds.X + 4, e.Bounds.Y + 4, 16, 16);
                e.Graphics.DrawRectangle(Pens.Black, e.Bounds.X + 4, e.Bounds.Y + 4, 16, 16);
                using (var tb = new SolidBrush(e.ForeColor)) e.Graphics.DrawString(it.DisplayText, e.Font, tb, e.Bounds.X + 26, e.Bounds.Y + 4);
            };
            _list.SelectedIndexChanged += (s, e) => { var it = _list.SelectedItem as SpoolmanItem; _btnOk.Enabled = it != null; if (it != null) try { _swatch.BackColor = ColorTranslator.FromHtml("#" + it.ColorHex); } catch { } };
            _list.DoubleClick += (s, e) => Pick();
            _btnOk.Click += (s, e) => Pick();
            _btnCancel.Click += (s, e) => { DialogResult = DialogResult.Cancel; Close(); };
            Controls.AddRange(new Control[] { _txtSearch, _swatch, _list, _status, _btnOk, _btnCancel });
            Load += async (s, e) => await LoadSpoolsAsync();
        }

        private async Task LoadSpoolsAsync()
        {
            if (string.IsNullOrEmpty(_host)) { _status.Text = "Set Spoolman Host in Settings first."; return; }
            try
            {
                using (var http = new HttpClient { Timeout = TimeSpan.FromSeconds(5) })
                {
                    var arr = JArray.Parse(await http.GetStringAsync($"http://{_host}:{_port}/api/v1/spool"));
                    foreach (var sp in arr)
                    {
                        if (sp["archived"]?.Value<bool>() == true) continue;
                        var fil = sp["filament"];
                        string com = (sp["comment"]?.ToString() ?? "") + " " + (fil?["comment"]?.ToString() ?? "");
                        var m = Regex.Match(com, @"(?:Creality\s*DB\s*ID|id)\s*[:=#]\s*(\d{5})", RegexOptions.IgnoreCase);
                        string hex = (fil?["color_hex"]?.ToString() ?? "FFFFFF").Trim().TrimStart('#').ToUpperInvariant();
                        if (hex.Length >= 6) hex = hex.Substring(0, 6);
                        else if (hex.Length == 3) hex = $"{hex[0]}{hex[0]}{hex[1]}{hex[1]}{hex[2]}{hex[2]}";
                        else hex = "FFFFFF";
                        _all.Add(new SpoolmanItem {
                            Id = sp["id"]?.Value<int>() ?? 0,
                            Vendor = fil?["vendor"]?["name"]?.ToString() ?? "Generic",
                            Material = fil?["material"]?.ToString() ?? "PLA",
                            FilamentName = fil?["name"]?.ToString() ?? "PLA",
                            ColorHex = hex,
                            InitialWeight = sp["initial_weight"]?.Value<double>() ?? 1000,
                            RemainingWeight = sp["remaining_weight"]?.Value<double>() ?? 1000,
                            CrealityDbId = m.Success ? m.Groups.Cast<Group>().Last().Value : ""
                        });
                    }
                    _all = _all.OrderBy(x => x.Id).ToList(); Filter();
                    _status.Text = $"{_all.Count} spool(s) loaded.";
                }
            }
            catch (Exception ex) { _status.Text = "Error: " + ex.Message; }
        }

        private void Filter()
        {
            string q = (_txtSearch.Text ?? "").Trim().ToLowerInvariant();
            _list.Items.Clear();
            foreach (var it in _all) if (string.IsNullOrEmpty(q) || it.DisplayText.ToLowerInvariant().Contains(q)) _list.Items.Add(it);
            if (_list.Items.Count > 0) _list.SelectedIndex = 0;
        }

        private void Pick() { SelectedSpool = _list.SelectedItem as SpoolmanItem; if (SelectedSpool != null) { DialogResult = DialogResult.OK; Close(); } }
    }
}