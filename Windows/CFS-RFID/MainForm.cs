using Newtonsoft.Json.Linq;
using System.Linq;
using System.Collections.Generic;
using PCSC;
using PCSC.Monitoring;
using System;
using System.Drawing;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Forms;
using static CFS_RFID.Utils;

namespace CFS_RFID
{
    public partial class MainForm : Form
    {
        private ISCardContext context = null;
        private Monitor monitor;
        private ICardReader icReader;
        private Reader reader;
        byte[] encKey;
        private string DbVersion = "0", FwVersion;
        private string MaterialColor, PrinterType, MaterialName, MaterialID, MaterialWeight;
        private readonly System.Windows.Forms.ToolTip toolTip = new System.Windows.Forms.ToolTip(), balloonTip = new System.Windows.Forms.ToolTip();
        private TagMemoryForm tagMemoryForm = null;
        private Label lblLoadSm;
        bool sidebarExpand = true;
        const int MaxWidth = 200;
        const int MinWidth = 0;
        bool isSmall = false;

        public MainForm()
        {
            InitializeComponent();
            sidebarPanel.Width = MinWidth;
            sidebarPanel.Visible = false;
            sidebarExpand = false;
            SetupSidebarUI();
        }

        private void MainForm_Load(object sender, EventArgs e)
        {

            BackColor = ColorTranslator.FromHtml("#F4F4F4");
            flowMenu.BackColor = ColorTranslator.FromHtml("#ffffff");
            sidebarPanel.BackColor = ColorTranslator.FromHtml("#ffffff");
            btnRead.BackColor = ColorTranslator.FromHtml("#1976D2");
            btnWrite.BackColor = ColorTranslator.FromHtml("#1976D2");
            lblAdd.ForeColor = ColorTranslator.FromHtml("#1976D2");
            lblAdd.AutoSize = false; lblAdd.Text = "Add to Spoolman"; lblAdd.TextAlign = ContentAlignment.MiddleCenter; lblAdd.Font = new Font("Microsoft Sans Serif", 8.5F, FontStyle.Bold); lblAdd.ForeColor = Color.White; lblAdd.BackColor = ColorTranslator.FromHtml("#C62828"); lblAdd.Cursor = Cursors.Hand; lblAdd.Location = new Point(btnRead.Left, lblAdd.Top - 2); lblAdd.Size = new Size(btnRead.Width, 32); lblAdd.UseCompatibleTextRendering = true; lblLoadSm = new Label { Text = "Load from Spoolman", AutoSize = false, TextAlign = ContentAlignment.MiddleCenter, Font = new Font("Microsoft Sans Serif", 8.5F, FontStyle.Bold), ForeColor = Color.White, BackColor = ColorTranslator.FromHtml("#2E7D32"), Cursor = Cursors.Hand, Location = new Point(btnWrite.Left, lblAdd.Top), Size = new Size(btnWrite.Width, 32), UseCompatibleTextRendering = true, Visible = Settings.GetSetting("EnableSm", false) }; lblLoadSm.Click += LblLoadSm_Click; (lblAdd.Parent ?? (Control)this).Controls.Add(lblLoadSm); lblLoadSm.BringToFront();
            lblSpoolStatus = new Label { Text = "Spoolman Spool: Not linked", AutoSize = false, TextAlign = ContentAlignment.MiddleCenter, Font = new Font("Microsoft Sans Serif", 7.75F, FontStyle.Bold), ForeColor = ColorTranslator.FromHtml("#1E3A8A"), BackColor = ColorTranslator.FromHtml("#EEF2FF"), BorderStyle = BorderStyle.FixedSingle, Cursor = Cursors.Hand, Location = new Point(btnRead.Left, lblAdd.Bottom + 3), Size = new Size(btnWrite.Right - btnRead.Left, 32), Visible = Settings.GetSetting("EnableSm", false) };
            lblSpoolStatus.Click += (s, ev) => OpenSpoolmanPicker(materialName.Text); (lblAdd.Parent ?? (Control)this).Controls.Add(lblSpoolStatus); lblSpoolStatus.BringToFront();
            vendorName.SelectedIndexChanged += (s, ev) => ScheduleSpoolmanAutoCheck(); materialName.SelectedIndexChanged += (s, ev) => ScheduleSpoolmanAutoCheck(); materialWeight.SelectedIndexChanged += (s, ev) => ScheduleSpoolmanAutoCheck(); btnColor.BackColorChanged += (s, ev) => ScheduleSpoolmanAutoCheck(); this.Shown += (s, ev) => ScheduleSpoolmanAutoCheck();

            chkAutoRead.Checked = Settings.GetSetting("AutoRead", false);
            chkAutoWrite.Checked = Settings.GetSetting("AutoWrite", false);
            chkAutoRead.CheckedChanged += ChkAutoRead_CheckedChanged;
            chkAutoWrite.CheckedChanged += ChkAutoWrite_CheckedChanged;
            if (!Settings.GetSetting("ShowMain", false))
            {
                Height -= 40;
                btnFrame.Top -= 45;
                isSmall = true;
            }

            materialName.Text = "PLA";
            materialWeight.Text = "1 KG";
            MaterialColor = "0000FF";
            btnColor.BackColor = ColorTranslator.FromHtml("#" + MaterialColor);
            btnMenu.ForeColor = BackColor;
            btnEdit.ForeColor = BackColor;
            btnDel.ForeColor = BackColor;
            btnAdd.ForeColor = BackColor;

            btnRead.FlatAppearance.BorderSize = 0;
            btnWrite.FlatAppearance.BorderSize = 0;
            btnColor.FlatAppearance.BorderSize = 0;
            btnDel.FlatAppearance.BorderSize = 0;
            btnEdit.FlatAppearance.BorderSize = 0;
            btnAdd.FlatAppearance.BorderSize = 0;
            btnMenu.FlatAppearance.BorderSize = 0;

            toolTip.SetToolTip(btnMenu, "Show Menu");
            toolTip.SetToolTip(btnDel, "Delete selected filament");
            toolTip.SetToolTip(btnEdit, "Edit selected filament");
            toolTip.SetToolTip(btnAdd, "Add a new filament");
            balloonTip.IsBalloon = true;

            printerModel.Items.AddRange(GetPrinterTypes());
            if (printerModel.Items.Count > 0)
            {
                try
                {
                    printerModel.SelectedIndex = Settings.GetSetting("printerType", 0);
                }
                catch
                {
                    printerModel.SelectedIndex = 0;
                }
            }
            else {
                Toast.Show(this,"Add a printer to get started", Toast.LENGTH_LONG, true);
                Timer delayTimer = new Timer();
                delayTimer.Interval = 1000;
                delayTimer.Tick += (s, ev) =>
                {
                    delayTimer.Stop();
                    OpenManage();
                };
                delayTimer.Start();
            }
                ConnectReader();
        }


        private void SetupSidebarUI()
        {
            flowMenu.Dock = DockStyle.Fill;
            flowMenu.AutoScroll = false; 
            AddMenuItem("nav_close", String.Empty, Properties.Resources.menu); 
            AddHeader("App");
            AddMenuItem("nav_settings", "Settings", Properties.Resources.settings);
            AddHeader("Printer Database");
            AddMenuItem("nav_manage", "Manage Printers", Properties.Resources.manage);
            AddMenuItem("nav_upload", "Upload Database", Properties.Resources.upload);
            AddMenuItem("nav_download", "Download Database", Properties.Resources.download);
            AddHeader("RFID Functions");
            AddMenuItem("nav_format", "Format Tag", Properties.Resources.format);
            AddMenuItem("nav_memory", "Read Tag Memory", Properties.Resources.memory);
        }

        private void AddHeader(string text)
        {
            Label lbl = new Label();
            lbl.Text = text.ToUpper();
            lbl.ForeColor = Color.Gray;
            lbl.Font = new Font("Calibri", 7, FontStyle.Bold);
            lbl.Size = new Size(MaxWidth, 30);
            lbl.TextAlign = ContentAlignment.BottomLeft;
            lbl.Padding = new Padding(10, 0, 0, 5);
            flowMenu.Controls.Add(lbl);
        }

        private void AddMenuItem(string id, string text, System.Drawing.Image icon)
        {
            Button btn = new Button();
            btn.Name = id;
            btn.Text = "    " + text;
            btn.Size = new Size(MaxWidth, 35);
            btn.FlatStyle = FlatStyle.Flat;
            btn.FlatAppearance.BorderSize = 0;
            btn.ForeColor = Color.Black;
            btn.Font = new Font("Microsoft Sans Serif", 9);
            btn.TextAlign = ContentAlignment.MiddleLeft;
            btn.ImageAlign = ContentAlignment.MiddleLeft;
            btn.Image = icon;
            btn.Padding = new Padding(10, 0, 0, 0);
            btn.TextImageRelation = TextImageRelation.ImageBeforeText;
            btn.Click += MenuItem_Click;
            flowMenu.Controls.Add(btn);
        }



        private void MenuItem_Click(object sender, EventArgs e)
        {
            Button clickedButton = (Button)sender;
            string menuId = clickedButton.Name;
            if (sidebarExpand) sidebarTimer.Start();
            switch (menuId)
            {
                case "nav_settings":
                    OpenSettings();
                    break;
                case "nav_upload":
                    OpenUpload();
                    break;
                case "nav_manage":
                    OpenManage();
                    break;
                case "nav_download":
                    OpenUpdate();
                    break;
                case "nav_format":
                    OpenFormat();
                    break;
                case "nav_memory":
                    OpenTagMemory();
                    break;

                default:
                    break;
            }
        }

        private void sidebarTimer_Tick(object sender, EventArgs e)
        {
            if (sidebarExpand)
            {
                sidebarPanel.Width -= 20;
                if (sidebarPanel.Width <= MinWidth)
                {
                    sidebarPanel.Width = MinWidth;
                    sidebarPanel.Visible = false;
                    sidebarExpand = false;
                    sidebarTimer.Stop();
                }
            }
            else
            {
                sidebarPanel.Width += 20;
                if (sidebarPanel.Width >= MaxWidth)
                {
                    sidebarPanel.Width = MaxWidth;
                    sidebarExpand = true;
                    sidebarTimer.Stop();
                }
            }
        }



        private void CardInserted(CardStatusEventArgs args)
        {
            try
            {
                icReader = context.ConnectReader(args.ReaderName, SCardShareMode.Shared, SCardProtocol.Any);
                reader = new Reader(icReader);
                byte[] uid = reader.GetData();
                if (uid == null) {
                    Invoke((MethodInvoker)delegate ()
                    {
                        Toast.Show(this, "Tag not compatible", Toast.LENGTH_LONG, true);
                    });
                    icReader.Dispose();
                    reader = null;
                    return;
                }
                if (!reader.LoadAuthenticationKeys(0, 0, KEY_DEFAULT))
                {
                    reader.LoadAuthenticationKeys(32, 0, KEY_DEFAULT);
                }
                encKey = CreateKey(uid);
                if (!reader.LoadAuthenticationKeys(0, 1, encKey))
                {
                    if (!reader.LoadAuthenticationKeys(32, 1, encKey))
                    {
                        Invoke((MethodInvoker)delegate ()
                        {
                            Toast.Show(this, "Failed to load encKey", Toast.LENGTH_SHORT);
                        });
                    }
                }
                Invoke((MethodInvoker)delegate ()
                {
                    lblUid.Text = BitConverter.ToString(uid).Replace("-", " ");
                    lblTagId.Visible = true;
                    if (string.IsNullOrEmpty(FwVersion))
                    {
                        FwVersion = ReaderVersion(reader);
                        Text = string.IsNullOrEmpty(FwVersion) ? "CFS RFID" : FwVersion;
                    }
                    if ((reader.Authentication10byte(7, 96, 0) || reader.Authentication6byte(7, 96, 0)))
                    {
                        balloonTip.Hide(imgEnc);
                        imgEnc.Visible = false;
                        lblUid.Left = lblTagId.Right;
                    }
                    else {
                        imgEnc.Visible = true;
                        balloonTip.SetToolTip(imgEnc, "Key: " + BitConverter.ToString(encKey).Replace("-", String.Empty));
                        lblUid.Left = imgEnc.Right;
                    }

                    if (tagMemoryForm != null && !tagMemoryForm.IsDisposed)
                    {
                        tagMemoryForm.UpdateReader(reader);
                    }

                    if (Settings.GetSetting("AutoRead", false))
                    {
                        ReadSpoolData();
                    }
                    else if (Settings.GetSetting("AutoWrite", false))
                    {
                        WriteSpoolData(MaterialID, MaterialColor, GetMaterialLength(MaterialWeight));
                    }
                });
            }
            catch { }
        }

        private void CardRemoved(CardStatusEventArgs args)
        {
            try
            {
                if (icReader != null)
                {
                    icReader.Dispose();
                    reader = null;
                }
                Invoke((MethodInvoker)delegate ()
                {
                    imgEnc.Visible = false;
                    lblUid.Text = string.Empty;
                    lblTagId.Visible = false;
                });
            }
            catch { }
        }


        private void ConnectReader()
        {
            lblConnect.Visible = true;
            lblConnect.ForeColor = Color.MediumSeaGreen;
            lblConnect.Text = "Connecting...";
            btnFrame.Visible = false;
            btnColor.Visible = false;
            lblAdd.Visible = false;
            chkAutoRead.Visible = false;
            chkAutoWrite.Visible = false;
            lblAutoRead.Visible = false;
            lblAutoWrite.Visible = false;
            materialWeight.Visible = false;
            ActiveControl = lblConnect;

            try
            {
                if (context == null)
                {
                    context = ContextFactory.Instance.Establish(SCardScope.System);
                }
                var readers = context.GetReaders();


                if (readers.Length > 0)
                {
                    monitor?.Dispose();
                    monitor = new Monitor(readers);
                    monitor.CardInserted += CardInserted;
                    monitor.CardRemoved += CardRemoved;
                    lblConnect.Visible = false;
                    lblConnect.Text = string.Empty;
                    btnFrame.Visible = true;
                    btnColor.Visible = true;
                    materialWeight.Visible = true;
                    lblAdd.Visible = Settings.GetSetting("EnableSm", false); if (lblLoadSm != null) lblLoadSm.Visible = lblAdd.Visible; if (lblSpoolStatus != null) { lblSpoolStatus.Visible = lblAdd.Visible; if (lblAdd.Visible) ScheduleSpoolmanAutoCheck(); }
                    chkAutoRead.Visible = Settings.GetSetting("ShowMain", false);
                    chkAutoWrite.Visible = Settings.GetSetting("ShowMain", false);
                    lblAutoRead.Visible = Settings.GetSetting("ShowMain", false);
                    lblAutoWrite.Visible = Settings.GetSetting("ShowMain", false);
                }
                else
                {

                    Toast.Show(this, "Connect Failed", Toast.LENGTH_SHORT);
                    lblConnect.Visible = true;
                    lblConnect.ForeColor = Color.IndianRed;
                    lblConnect.Text = "No Reader Found\nClick here to connect";
                    btnFrame.Visible = false;
                    btnColor.Visible = false;
                    lblAdd.Visible = false;
                    chkAutoRead.Visible = false;
                    chkAutoWrite.Visible = false;
                    lblAutoRead.Visible = false;
                    lblAutoWrite.Visible = false;
                    materialWeight.Visible = false;
                    ActiveControl = lblConnect;

                }
            }
            catch (Exception e)
            {
                lblConnect.Visible = true;
                lblConnect.ForeColor = Color.IndianRed;
                lblConnect.Text = "NFC reader failed";
                btnFrame.Visible = false;
                btnColor.Visible = false;
                lblAdd.Visible = false;
                chkAutoRead.Visible = false;
                chkAutoWrite.Visible = false;
                lblAutoRead.Visible = false;
                lblAutoWrite.Visible = false;
                materialWeight.Visible = false;
                ActiveControl = lblConnect;
                Toast.Show(this, e.Message, Toast.LENGTH_LONG, true);
            }
        }

 

        public void ReadSpoolData()
        {
            try
            {
                if (reader == null)
                {
                    Toast.Show(this, "Reader not connected", Toast.LENGTH_SHORT, true);
                }
                else
                {
                    if ((reader.Authentication10byte(7, 96, 0) || reader.Authentication6byte(7, 96, 0)))
                    {
                        Toast.Show(this, "Empty tag", Toast.LENGTH_SHORT);
                    }
                    else
                    {
                        string tagData = ReadTag(reader);
                        if (tagData != null && tagData.Length >= 40)
                        {
                            try
                            {
                                string materialId = tagData.Substring(12, 5);
                                string printerType = tagData.Substring(48).Trim();
                                if (printerModel.FindStringExact(printerType) != -1)
                                {
                                    printerModel.SelectedIndex = printerModel.FindStringExact(printerType);
                                    Application.DoEvents();
                                }
                                MaterialColor = tagData.Substring(18, 6);
                                string length = tagData.Substring(24, 4); _lastReadTagSerial = tagData.Substring(28, 6); _lastReadReserve = (tagData.Length >= 40 ? tagData.Substring(34, 6).ToUpperInvariant() : ""); int tagSid = 0; int.TryParse(_lastReadTagSerial, out tagSid); bool isCustomSm = (_lastReadReserve == "534D00" && tagSid > 0 && tagSid < 100000) || (tagSid > 1 && tagSid < 100000); if (isCustomSm) LookupSpoolmanByIdAsync(tagSid); else SetActiveSpoolmanSpool(0, null);
                                btnColor.BackColor = ColorTranslator.FromHtml("#" + MaterialColor);
                                int wIdx = materialWeight.FindStringExact(GetMaterialWeight(length));
                                if (wIdx != -1) { materialWeight.SelectedIndex = wIdx; MaterialWeight = materialWeight.SelectedItem.ToString(); }

                                string[] materialInfo = GetMaterialName(materialId);
                                if (materialInfo == null)
                                {
                                    foreach (string pt in GetPrinterTypes())
                                    {
                                        LoadMaterials(pt);
                                        materialInfo = GetMaterialName(materialId);
                                        if (materialInfo != null)
                                        {
                                            int pIdx = printerModel.FindStringExact(pt);
                                            if (pIdx != -1) { printerModel.SelectedIndex = pIdx; Application.DoEvents(); }
                                            break;
                                        }
                                    }
                                    if (materialInfo == null && printerModel.SelectedItem != null)
                                        LoadMaterials(printerModel.SelectedItem.ToString());
                                }
                                if (materialInfo != null && materialInfo.Length >= 2)
                                {
                                    MaterialName = materialInfo[0];
                                    MaterialID = materialId;
                                    int vIdx = vendorName.FindStringExact(materialInfo[1]);
                                    if (vIdx != -1) { vendorName.SelectedIndex = vIdx; Application.DoEvents(); }
                                    int mIdx = materialName.FindStringExact(MaterialName);
                                    if (mIdx != -1) { materialName.SelectedIndex = mIdx; Application.DoEvents(); }
                                    Toast.Show(this, "Data read from tag", Toast.LENGTH_SHORT);
                                }
                                else
                                {
                                    Toast.Show(this, "Color & weight loaded (ID " + materialId + " not in DB)", Toast.LENGTH_LONG);
                                }
                            }
                            catch
                            {
                                Toast.Show(this, "Error reading tag", Toast.LENGTH_SHORT, true);
                            }
                        }
                    }
                }
            }
            catch (Exception e)
            {
                Toast.Show(this, e.Message, Toast.LENGTH_LONG, true);
            }
        }


        void WriteSpoolData(string MaterialID, string Color, string Length)
        {
            bool encrypted = false;
            string filamentId = "1" + MaterialID;
            string vendorId = "0276";
            string color = "0" + Color;
            string serialNum = (_activeSpoolmanId > 0 && _activeSpoolmanId < 100000) ? _activeSpoolmanId.ToString("D6") : "000001";
            string reserve = (_activeSpoolmanId > 0 && _activeSpoolmanId < 100000) ? "534D0000000000" : "00000000000000";
            string tagData = "AB124" + vendorId + "A2" + filamentId + color + Length + serialNum + reserve + printerModel.Text;
            string paddedData = tagData.PadRight(96, ' ');
            byte[] fullDataBytes = Encoding.UTF8.GetBytes(paddedData);
            try
            {
                if (reader == null)
                {
                    Toast.Show(this, "Reader not connected", Toast.LENGTH_SHORT, true);
                    return;
                }

                if (reader.Authentication6byte(4, 96, 1) || reader.Authentication10byte(4, 96, 1))
                {
                    encrypted = true;
                }

                int keyS1 = encrypted ? 1 : 0;
                if (reader.Authentication6byte(4, 96, (byte)keyS1) || reader.Authentication10byte(4, 96, (byte)keyS1))
                {
                    byte[] s1Raw = new byte[48];
                    Array.Copy(fullDataBytes, 0, s1Raw, 0, 48);
                    byte[] s1ToDisk = CipherData(1, s1Raw);
                    for (int i = 0; i < 3; i++)
                    {
                        byte[] blockData = new byte[16];
                        Array.Copy(s1ToDisk, i * 16, blockData, 0, 16);
                        reader.UpdateBinaryBlocks((byte)(4 + i), 16, blockData);
                    }
                    if (!encrypted)
                    {
                        byte[] trailer = reader.ReadBinaryBlocks(7, 16);
                        if (trailer != null)
                        {
                            Array.Copy(encKey, 0, trailer, 0, 6);
                            Array.Copy(encKey, 0, trailer, 10, 6);
                            reader.UpdateBinaryBlocks(7, 16, trailer);
                            encrypted = true;
                            imgEnc.Visible = true;
                            lblUid.Left = imgEnc.Right;
                            balloonTip.SetToolTip(imgEnc, "Key: " + BitConverter.ToString(encKey).Replace("-", ""));
                        }
                    }
                }
                else
                {
                    Toast.Show(this, "Failed to authenticate", Toast.LENGTH_SHORT, true);
                    return;
                }
                if (reader.Authentication6byte(8, 96, 0) || reader.Authentication10byte(8, 96, 0))
                {
                    byte[] s2ToDisk = new byte[48];
                    Array.Copy(fullDataBytes, 48, s2ToDisk, 0, 48);
                    for (int i = 0; i < 3; i++)
                    {
                        byte[] blockData = new byte[16];
                        Array.Copy(s2ToDisk, i * 16, blockData, 0, 16);
                        reader.UpdateBinaryBlocks((byte)(8 + i), 16, blockData);
                    }
                }
                Toast.Show(this, "Data written to tag", Toast.LENGTH_SHORT); _smCache = null; if (_activeSpoolmanId > 0) LookupSpoolmanByIdAsync(_activeSpoolmanId); else ScheduleSpoolmanAutoCheck();
            }
            catch (Exception e)
            {
                Toast.Show(this, e.Message, Toast.LENGTH_LONG, true);
            }
        }


        private void OpenSettings()
        {
            try
            {
                SettingsForm settingsForm = new SettingsForm
                {
                    StartPosition = FormStartPosition.CenterParent
                };
                DialogResult result = settingsForm.ShowDialog();
                lblAdd.Visible = Settings.GetSetting("EnableSm", false); if (lblLoadSm != null) lblLoadSm.Visible = lblAdd.Visible;
                chkAutoRead.Visible = Settings.GetSetting("ShowMain", false);
                chkAutoWrite.Visible = Settings.GetSetting("ShowMain", false);
                lblAutoRead.Visible = Settings.GetSetting("ShowMain", false);
                lblAutoWrite.Visible = Settings.GetSetting("ShowMain", false);
                if (!Settings.GetSetting("ShowMain", false))
                {
                    if (!isSmall)
                    {
                        Height -= 40;
                        btnFrame.Top -= 45;
                        isSmall = true;
                    }
                }
                else {
                    if (isSmall)
                    {
                        Height += 40;
                        btnFrame.Top += 45;
                        isSmall = false;
                    }
                }
                settingsForm.Dispose();
            }
            catch { }
        }


        private void OpenManage()
        {
            try
            {
                ManageForm manageForm = new ManageForm
                {
                    StartPosition = FormStartPosition.CenterParent
                };
                DialogResult result = manageForm.ShowDialog();
                if (result == DialogResult.OK)
                {
                    printerModel.Items.Clear();
                    printerModel.Items.AddRange(GetPrinterTypes());
                    if (printerModel.Items.Count > 0)
                    {
                        printerModel.SelectedIndex = 0;
                    }
                    Toast.Show(this, "Printer added", Toast.LENGTH_SHORT);
                }
                else if (result == DialogResult.No)
                {
                    printerModel.Items.Clear();
                    printerModel.Items.AddRange(GetPrinterTypes());
                    if (printerModel.Items.Count > 0)
                    {
                        printerModel.SelectedIndex = 0;
                    }
                    Toast.Show(this, "Printer removed", Toast.LENGTH_SHORT);
                }
                manageForm.Dispose();
            }
            catch { }
        }


        private void OpenUpdate()
        {
            try
            {
                UpdateForm updateForm = new UpdateForm
                {
                    SelectedPrinter = PrinterType,
                    StartPosition = FormStartPosition.CenterParent
                };
                DialogResult result = updateForm.ShowDialog();
                if (result == DialogResult.OK)
                {
                    vendorName.Items.Clear();
                    materialName.Items.Clear();
                    LoadMaterials(PrinterType);
                    DbVersion = GetDatabaseVersion(PrinterType);
                    vendorName.Items.AddRange(GetMaterialBrands());
                    vendorName.SelectedIndex = 0;
                }
                else if (result == DialogResult.No)
                {
                    Toast.Show(this, "No printer selected", Toast.LENGTH_SHORT);
                }
                updateForm.Dispose();
            }
            catch { }
        }

        private void OpenUpload()
        {
            try
            {
                UploadForm uploadForm = new UploadForm
                {
                    SelectedPrinter = PrinterType,
                    StartPosition = FormStartPosition.CenterParent
                };
                DialogResult result = uploadForm.ShowDialog();
                if (result == DialogResult.OK)
                {
                    vendorName.Items.Clear();
                    materialName.Items.Clear();
                    LoadMaterials(PrinterType);
                    DbVersion = GetDatabaseVersion(PrinterType);
                    vendorName.Items.AddRange(GetMaterialBrands());
                    vendorName.SelectedIndex = 0;
                }
                else if (result == DialogResult.No)
                {
                    Toast.Show(this, "No printer selected", Toast.LENGTH_SHORT);
                }
                uploadForm.Dispose();
            }
            catch { }
        }

        private void OpenFormat()
        {
            try
            {
                DialogResult result = MessageBox.Show(this,
                    "This will erase the tag and set the default MIFARE key",
                    "Format tag",
                    MessageBoxButtons.OKCancel,
                    MessageBoxIcon.Question, MessageBoxDefaultButton.Button2);
                if (result == DialogResult.OK)
                {
                    if (reader == null)
                    {
                        Toast.Show(this, "Error formatting tag", Toast.LENGTH_SHORT, true);
                    }
                    else
                    {
                        FormatTag(reader);
                        imgEnc.Visible = false;
                        lblUid.Left = lblTagId.Right;
                        Toast.Show(this, "Tag formatted", Toast.LENGTH_SHORT);
                    }
                }
            }
            catch (Exception ex)
            {
                Toast.Show(this, ex.Message, Toast.LENGTH_LONG, true);
            }
        }

        private void OpenTagMemory()
        {
            tagMemoryForm = new TagMemoryForm(reader)
            {
                StartPosition = FormStartPosition.CenterParent
            };
            tagMemoryForm.ShowDialog();
        }

        private void BtnRead_Click(object sender, EventArgs e)
        {
            ReadSpoolData();
        }

        private void BtnWrite_Click(object sender, EventArgs e)
        {
            WriteSpoolData(MaterialID, MaterialColor, GetMaterialLength(MaterialWeight));
        }

        private void OpenWindowsColorPalette(List<SpoolmanItem> spools = null)
        {
            var custom = new List<int>();
            if (spools != null)
            {
                foreach (var sp in spools)
                {
                    if (sp.ColorHex != null && sp.ColorHex.Length == 6 && custom.Count < 16)
                    {
                        try {
                            Color col = ColorTranslator.FromHtml("#" + sp.ColorHex);
                            int bgr = col.R | (col.G << 8) | (col.B << 16);
                            if (!custom.Contains(bgr)) custom.Add(bgr);
                        } catch { }
                    }
                }
            }
            ColorDialog dlg = new ColorDialog { AllowFullOpen = true, FullOpen = true, AnyColor = true, Color = ColorTranslator.FromHtml("#" + MaterialColor) };
            if (custom.Count > 0) dlg.CustomColors = custom.ToArray();
            if (dlg.ShowDialog(this) == DialogResult.OK)
            {
                MaterialColor = (dlg.Color.ToArgb() & 0x00FFFFFF).ToString("X6");
                btnColor.BackColor = dlg.Color;
            }
        }

        private async void BtnColor_Click(object sender, EventArgs e)
        {
            if (!Settings.GetSetting("EnableSm", false)) { OpenWindowsColorPalette(); return; }
            List<SpoolmanItem> all = new List<SpoolmanItem>();
            try { all = await FetchSpoolmanItemsAsync(); } catch { }
            if (all.Count == 0) { OpenWindowsColorPalette(); return; }

            string matId = (MaterialID ?? "").Trim(), vTxt = (vendorName.Text ?? "").Trim(), mTxt = (materialName.Text ?? "").Trim();
            var matching = all.FindAll(sp =>
                (!string.IsNullOrEmpty(matId) && sp.CrealityDbId == matId && (string.Equals(vTxt, "Generic", StringComparison.OrdinalIgnoreCase) || string.Equals(sp.Vendor, vTxt, StringComparison.OrdinalIgnoreCase))) ||
                (string.Equals(sp.Vendor, vTxt, StringComparison.OrdinalIgnoreCase) && !string.IsNullOrEmpty(mTxt) && (string.Equals(sp.FilamentName, mTxt, StringComparison.OrdinalIgnoreCase) || sp.FilamentName.IndexOf(mTxt, StringComparison.OrdinalIgnoreCase) >= 0 || mTxt.IndexOf(sp.FilamentName, StringComparison.OrdinalIgnoreCase) >= 0))
            );
            var otherHexes = new List<string>();
            foreach (var sp in all)
                if (!string.IsNullOrEmpty(sp.ColorHex) && !matching.Exists(x => x.ColorHex == sp.ColorHex) && !otherHexes.Contains(sp.ColorHex))
                    otherHexes.Add(sp.ColorHex);

            bool openWinPalette = false;
            using (Form dlg = new Form { Text = "Spoolman-Farbe wählen", Size = new Size(360, 340), StartPosition = FormStartPosition.CenterParent, FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false, MinimizeBox = false, BackColor = ColorTranslator.FromHtml("#F4F4F4") })
            {
                var panel = new FlowLayoutPanel { Location = new Point(12, 10), Size = new Size(320, 242), AutoScroll = true, FlowDirection = FlowDirection.TopDown, WrapContents = false };
                panel.Controls.Add(new Label { Text = matching.Count > 0 ? $"Farben für {vTxt} {mTxt} in Spoolman:" : $"Keine Spule für {vTxt} {mTxt} – alle Spoolman-Farben:", AutoSize = true, Font = new Font("Microsoft Sans Serif", 8.5F, FontStyle.Bold), Margin = new Padding(0, 2, 0, 6) });
                foreach (var sp in matching)
                {
                    var row = new Button { Size = new Size(296, 32), TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(34, 0, 4, 0), BackColor = Color.White, FlatStyle = FlatStyle.Flat, Cursor = Cursors.Hand, Text = $"#{sp.Id} · #{sp.ColorHex} ({Math.Round(sp.RemainingWeight)}g übrig)" };
                    var sw = new Panel { Location = new Point(6, 5), Size = new Size(22, 20), BorderStyle = BorderStyle.FixedSingle };
                    try { sw.BackColor = ColorTranslator.FromHtml("#" + sp.ColorHex); } catch { sw.BackColor = Color.Gray; }
                    row.Controls.Add(sw);
                    var picked = sp;
                    row.Click += (s2, e2) => { MaterialColor = picked.ColorHex; btnColor.BackColor = sw.BackColor; int sc = matching.FindAll(x => ColorDistSq(x.ColorHex, picked.ColorHex) <= 400).Count; string mMore = sc > 1 ? $" + {sc - 1} more (click to pick)" : ""; SetActiveSpoolmanSpool(picked.Id, $"{picked.Vendor} {picked.FilamentName} | {Math.Round(picked.RemainingWeight)}g left{mMore}"); dlg.Close(); };
                    panel.Controls.Add(row);
                }
                if (matching.Count > 0 && otherHexes.Count > 0)
                    panel.Controls.Add(new Label { Text = "Weitere definierte Farben in Spoolman:", AutoSize = true, Font = new Font("Microsoft Sans Serif", 8.5F, FontStyle.Bold), Margin = new Padding(0, 10, 0, 6) });
                foreach (var hx in otherHexes)
                {
                    var row = new Button { Size = new Size(296, 30), TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(34, 0, 4, 0), BackColor = Color.White, FlatStyle = FlatStyle.Flat, Cursor = Cursors.Hand, Text = $"#{hx}" };
                    var sw = new Panel { Location = new Point(6, 4), Size = new Size(22, 20), BorderStyle = BorderStyle.FixedSingle };
                    try { sw.BackColor = ColorTranslator.FromHtml("#" + hx); } catch { sw.BackColor = Color.Gray; }
                    row.Controls.Add(sw);
                    string chosenHex = hx;
                    row.Click += (s2, e2) => { MaterialColor = chosenHex; btnColor.BackColor = sw.BackColor; dlg.Close(); };
                    panel.Controls.Add(row);
                }
                Button btnNew = new Button { Text = "Neue Farbe wählen (Windows-Farbpalette)...", Location = new Point(12, 260), Size = new Size(320, 32), BackColor = ColorTranslator.FromHtml("#1976D2"), ForeColor = Color.White, FlatStyle = FlatStyle.Flat, Font = new Font("Microsoft Sans Serif", 8.5F, FontStyle.Bold), Cursor = Cursors.Hand };
                btnNew.Click += (s2, e2) => { openWinPalette = true; dlg.Close(); };
                dlg.Controls.Add(panel);
                dlg.Controls.Add(btnNew);
                dlg.ShowDialog(this);
            }
            if (openWinPalette) OpenWindowsColorPalette(all);
        }

        private void MaterialWeight_SelectedIndexChanged(object sender, EventArgs e)
        {
            try
            {
                MaterialWeight = materialWeight.Items[materialWeight.SelectedIndex].ToString();
            }
            catch { }
        }

        private void PrinterModel_SelectedIndexChanged(object sender, EventArgs e)
        {
            try
            {
                PrinterType = printerModel.Items[printerModel.SelectedIndex].ToString();
                LoadMaterials(PrinterType);
                DbVersion = GetDatabaseVersion(PrinterType);
                vendorName.Items.Clear();
                materialName.Items.Clear();
                vendorName.Items.AddRange(GetMaterialBrands());
                vendorName.SelectedIndex = 0;
            }
            catch { }
        }

        void AddFilament()
        {
            try
            {
                FilamentForm filamentForm = new FilamentForm
                {
                    SelkectedFilament = MaterialID,
                    IsEdit = false,
                    StartPosition = FormStartPosition.CenterParent
                };
                DialogResult result = filamentForm.ShowDialog();
                if (result == DialogResult.OK)
                {
                    SaveMaterials(PrinterType, DbVersion);
                    vendorName.Items.Clear();
                    materialName.Items.Clear();
                    LoadMaterials(PrinterType);
                    DbVersion = GetDatabaseVersion(PrinterType);
                    vendorName.Items.AddRange(GetMaterialBrands());
                    vendorName.SelectedIndex = 0;

                }
                filamentForm.Dispose();
            }
            catch { }
        }

        void EditFilament()
        {
            try
            {
                FilamentForm filamentForm = new FilamentForm
                {
                    SelkectedFilament = MaterialID,
                    IsEdit = true,
                    StartPosition = FormStartPosition.CenterParent
                };
                DialogResult result = filamentForm.ShowDialog();
                if (result == DialogResult.OK)
                {
                    SaveMaterials(PrinterType, DbVersion);
                    vendorName.Items.Clear();
                    materialName.Items.Clear();
                    LoadMaterials(PrinterType);
                    DbVersion = GetDatabaseVersion(PrinterType);
                    vendorName.Items.AddRange(GetMaterialBrands());
                    vendorName.SelectedIndex = 0;

                }
                filamentForm.Dispose();
            }
            catch { }
        }

        void DeleteFilament()
        {
            try
            {
                DialogResult result = MessageBox.Show(this,
                    "Do you want to Delete?\n\n    "
                    + vendorName.Text + "\n    "
                    + materialName.Text,
                    "Delete Filament",
                    MessageBoxButtons.OKCancel,
                    MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2);
                if (result == DialogResult.OK)
                {
                    RemoveMaterial(MaterialID);
                    SaveMaterials(PrinterType, DbVersion);
                    vendorName.Items.Clear();
                    materialName.Items.Clear();
                    LoadMaterials(PrinterType);
                    DbVersion = GetDatabaseVersion(PrinterType);
                    vendorName.Items.AddRange(GetMaterialBrands());
                    vendorName.SelectedIndex = 0;
                }
            }
            catch { }
        }

        private void BtnDel_Click(object sender, EventArgs e)
        {
            DeleteFilament();
        }

        private void BtnAdd_Click(object sender, EventArgs e)
        {
            AddFilament();
        }

        private void BtnEdit_Click(object sender, EventArgs e)
        {
            EditFilament();
        }

        private void LblConnect_Click(object sender, EventArgs e)
        {
            ConnectReader();
        }

        private void BtnDel_MouseLeave(object sender, EventArgs e)
        {
            toolTip.Hide(btnDel);
        }

        private void BtnEdit_MouseLeave(object sender, EventArgs e)
        {
            toolTip.Hide(btnEdit);
        }

        private void ImgEnc_MouseLeave(object sender, EventArgs e)
        {
            balloonTip.Hide(imgEnc);
        }

        private void MainForm_LocationChanged(object sender, EventArgs e)
        {
            if (Toast.currentToastInstance != null && !Toast.currentToastInstance.IsDisposed)
            {
                Toast.currentToastInstance.UpdatePosition(this);
            }
        }

        private void MainForm_Click(object sender, EventArgs e)
        {
            if (sidebarExpand) sidebarTimer.Start();
        }

        private void ImgEnc_Click(object sender, EventArgs e)
        {
            try
            {
                Clipboard.Clear();
                Clipboard.SetText("UID: " + lblUid.Text + "\r\nKey: " + BitConverter.ToString(encKey).Replace("-", String.Empty));
                Toast.Show(this, "Key copied to clipboard", Toast.LENGTH_SHORT);
            }
            catch { }
        }

        private void BtnMenu_Click(object sender, EventArgs e)
        {
            if (sidebarTimer.Enabled) return;
            if (!sidebarExpand)
            {
                sidebarPanel.Visible = true;
            }
            sidebarTimer.Start();
        }

        private void MainForm_MouseMove(object sender, MouseEventArgs e)
        {
            if (sidebarExpand) sidebarTimer.Start();
        }

        private void BtnMenu_MouseLeave(object sender, EventArgs e)
        {
            toolTip.Hide(btnMenu);
        }

        private Label lblSpoolStatus;
        private int _activeSpoolmanId = 0; private string _lastReadTagSerial = ""; private string _lastReadReserve = "";
        private List<SpoolmanItem> _smCache = null;
        private DateTime _smCacheTime = DateTime.MinValue;
        private int _smCheckGen = 0;

        private void SetActiveSpoolmanSpool(int id, string detail, bool multiWarn = false)
        {
            _activeSpoolmanId = id > 0 ? id : 0;
            if (lblSpoolStatus == null) return;
            if (_activeSpoolmanId > 0 && multiWarn) { lblSpoolStatus.BackColor = ColorTranslator.FromHtml("#FEF3C7"); lblSpoolStatus.ForeColor = ColorTranslator.FromHtml("#92400E"); lblSpoolStatus.Text = $"Spoolman: #{_activeSpoolmanId}\n{detail}"; }
            else if (_activeSpoolmanId > 0) { lblSpoolStatus.BackColor = ColorTranslator.FromHtml("#ECFDF5"); lblSpoolStatus.ForeColor = ColorTranslator.FromHtml("#065F46"); lblSpoolStatus.Text = string.IsNullOrEmpty(detail) ? $"Spoolman Spool: #{_activeSpoolmanId}" : $"Spoolman Spool: #{_activeSpoolmanId}\n{detail}"; }
            else { lblSpoolStatus.BackColor = ColorTranslator.FromHtml("#F1F5F9"); lblSpoolStatus.ForeColor = ColorTranslator.FromHtml("#475569"); lblSpoolStatus.Text = string.IsNullOrEmpty(detail) ? "Spoolman Spool: Not linked" : detail; }
        }

        private async Task<List<SpoolmanItem>> FetchSpoolmanItemsAsync()
        {
            if (_smCache != null && (DateTime.UtcNow - _smCacheTime).TotalSeconds < 10) return _smCache;
            string host = Settings.GetSetting("SmHost", String.Empty).Trim(); int port = Settings.GetSetting("SmPort", 7912);
            if (string.IsNullOrEmpty(host)) return new List<SpoolmanItem>();
            using (var http = new System.Net.Http.HttpClient { Timeout = TimeSpan.FromSeconds(4) })
            {
                var arr = Newtonsoft.Json.Linq.JArray.Parse(await http.GetStringAsync($"http://{host}:{port}/api/v1/spool"));
                var list = new List<SpoolmanItem>();
                foreach (var sp in arr)
                {
                    if (sp["archived"]?.Value<bool>() == true) continue;
                    var fil = sp["filament"]; string com = (sp["comment"]?.ToString() ?? "") + " " + (fil?["comment"]?.ToString() ?? "");
                    var m = System.Text.RegularExpressions.Regex.Match(com, @"(?:Creality\s*DB\s*ID|id)\s*[:=#]\s*(\d{5})", System.Text.RegularExpressions.RegexOptions.IgnoreCase);
                    string hex = (fil?["color_hex"]?.ToString() ?? "FFFFFF").Trim().TrimStart('#').ToUpperInvariant();
                    if (hex.Length >= 6) hex = hex.Substring(0, 6);
                    list.Add(new SpoolmanItem { Id = sp["id"]?.Value<int>() ?? 0, Vendor = fil?["vendor"]?["name"]?.ToString() ?? "Generic", Material = fil?["material"]?.ToString() ?? "PLA", FilamentName = fil?["name"]?.ToString() ?? "PLA", ColorHex = hex, InitialWeight = sp["initial_weight"]?.Value<double>() ?? 1000, RemainingWeight = sp["remaining_weight"]?.Value<double>() ?? 1000, CrealityDbId = m.Success ? m.Groups[1].Value : "", LotNr = (sp["lot_nr"]?.ToString() ?? "").Trim() });
                }
                _smCache = list; _smCacheTime = DateTime.UtcNow; return list;
            }
        }

        private async void LookupSpoolmanByIdAsync(int sid)
        {
            if (!Settings.GetSetting("EnableSm", false) || sid <= 0) return;
            SetActiveSpoolmanSpool(sid, "loading...");
            try { var sp = (await FetchSpoolmanItemsAsync()).Find(x => x.Id == sid); if (sp != null) SetActiveSpoolmanSpool(sp.Id, $"{sp.Vendor} {sp.FilamentName} | {Math.Round(sp.RemainingWeight)}g left"); } catch { }
        }

        private static int ColorDistSq(string h1, string h2)
        {
            if (h1 == null || h2 == null || h1.Length != 6 || h2.Length != 6) return 999999;
            try {
                int dr = Convert.ToInt32(h1.Substring(0,2),16) - Convert.ToInt32(h2.Substring(0,2),16);
                int dg = Convert.ToInt32(h1.Substring(2,2),16) - Convert.ToInt32(h2.Substring(2,2),16);
                int db = Convert.ToInt32(h1.Substring(4,2),16) - Convert.ToInt32(h2.Substring(4,2),16);
                return dr*dr + dg*dg + db*db;
            } catch { return 999999; }
        }

        private async void ScheduleSpoolmanAutoCheck()
        {
            if (!Settings.GetSetting("EnableSm", false)) return;
            int gen = ++_smCheckGen; await Task.Delay(300); if (gen != _smCheckGen) return;
            try
            {
                string matId = (MaterialID ?? "").Trim(), vTxt = (vendorName.Text ?? "").Trim(), mTxt = (materialName.Text ?? "").Trim(), wantHex = (MaterialColor ?? "").Trim().TrimStart('#').ToUpperInvariant();
                var all = await FetchSpoolmanItemsAsync(); if (gen != _smCheckGen) return;
                var typeMatches = all.FindAll(sp =>
                    (!string.IsNullOrEmpty(matId) && sp.CrealityDbId == matId && (string.Equals(vTxt, "Generic", StringComparison.OrdinalIgnoreCase) || string.Equals(sp.Vendor, vTxt, StringComparison.OrdinalIgnoreCase))) ||
                    (string.Equals(sp.Vendor, vTxt, StringComparison.OrdinalIgnoreCase) && !string.IsNullOrEmpty(mTxt) && (string.Equals(sp.FilamentName, mTxt, StringComparison.OrdinalIgnoreCase) || sp.FilamentName.IndexOf(mTxt, StringComparison.OrdinalIgnoreCase) >= 0 || mTxt.IndexOf(sp.FilamentName, StringComparison.OrdinalIgnoreCase) >= 0))
                );
                if (typeMatches.Count == 0)
                {
                    SetActiveSpoolmanSpool(0, "Spoolman: Not found yet\nUse \"Add to Spoolman\"");
                    return;
                }
                if (!string.IsNullOrEmpty(_lastReadTagSerial) && _lastReadReserve != "534D00") { var lotHit = typeMatches.Find(sp => sp.LotNr == _lastReadTagSerial && ColorDistSq(sp.ColorHex, wantHex) <= 400); if (lotHit != null) { SetActiveSpoolmanSpool(lotHit.Id, $"{lotHit.Vendor} {lotHit.FilamentName} | {Math.Round(lotHit.RemainingWeight)}g left"); return; } }
                string wSel = (materialWeight.Text ?? "1 KG").ToUpperInvariant();
                double wantG = wSel.Contains("750") ? 750 : (wSel.Contains("500") ? 500 : (wSel.Contains("250") ? 250 : 1000));
                var sizeMatches = typeMatches.FindAll(sp => Math.Abs((sp.InitialWeight > 0 ? sp.InitialWeight : 1000) - wantG) <= 120);
                if (sizeMatches.Count == 0) { SetActiveSpoolmanSpool(0, $"Spoolman: Not found yet for {wSel}\n({typeMatches.Count}x in other sizes)"); return; }
                sizeMatches.Sort((a, b) => ColorDistSq(a.ColorHex, wantHex).CompareTo(ColorDistSq(b.ColorHex, wantHex)));
                var close = sizeMatches.FindAll(sp => ColorDistSq(sp.ColorHex, wantHex) <= 400); var near = sizeMatches.FindAll(sp => ColorDistSq(sp.ColorHex, wantHex) <= 10000);
                if (close.Count == 1 && near.Count == 1)
                {
                    var sp = close[0];
                    SetActiveSpoolmanSpool(sp.Id, $"{sp.Vendor} {sp.FilamentName} | {Math.Round(sp.RemainingWeight)}g left");
                }
                else if (near.Count > 0)
                {
                    close = near;
                    close.Sort((a, b) => a.RemainingWeight.CompareTo(b.RemainingWeight));
                    var best = close[0];
                    string extraTxt = close.Count > 1 ? $" + {close.Count - 1} more (click to pick)" : "";
                    SetActiveSpoolmanSpool(best.Id, $"{best.Vendor} {best.FilamentName} | {Math.Round(best.RemainingWeight)}g left{extraTxt}", close.Count > 1);
                }
                else
                {
                    var best = sizeMatches[0];
                    SetActiveSpoolmanSpool(0, $"Spoolman: {sizeMatches.Count}x {mTxt} in other colors\nClosest: #{best.Id} (#{best.ColorHex}) · Click to pick");
                    if (lblSpoolStatus != null) { lblSpoolStatus.BackColor = ColorTranslator.FromHtml("#FEF3C7"); lblSpoolStatus.ForeColor = ColorTranslator.FromHtml("#92400E"); }
                }
            }
            catch { }
        }
        private void LblLoadSm_Click(object sender, EventArgs e)
        {
            OpenSpoolmanPicker(""); } private void OpenSpoolmanPicker(string filter) { using (var pk = new SpoolmanPickerForm(Settings.GetSetting("SmHost", String.Empty), Settings.GetSetting("SmPort", 7912), filter))
            {
                if (pk.ShowDialog(this) == DialogResult.OK && pk.SelectedSpool != null)
                {
                    var sp = pk.SelectedSpool;
                    MaterialColor = sp.ColorHex;
                    btnColor.BackColor = ColorTranslator.FromHtml("#" + MaterialColor);

                    string targetVendor = sp.Vendor;
                    string targetMat = sp.FilamentName;

                    if (!string.IsNullOrEmpty(sp.CrealityDbId))
                    {
                        var dbMat = GetMaterialByID(sp.CrealityDbId);
                        if (dbMat != null)
                        {
                            targetVendor = dbMat.FilamentVendor.Trim();
                            targetMat = dbMat.FilamentName.Trim();
                        }
                    }

                    int vi = vendorName.FindStringExact(targetVendor);
                    if (vi < 0) vi = vendorName.FindString(targetVendor);
                    if (vi < 0) vi = vendorName.FindStringExact("Generic");
                    if (vi < 0) vi = vendorName.FindString("Generic");
                    if (vi >= 0) vendorName.SelectedIndex = vi;

                    int mi = materialName.FindStringExact(targetMat);
                    if (mi < 0) mi = materialName.FindString(targetMat);
                    if (mi < 0) mi = materialName.FindStringExact(sp.Material);
                    if (mi < 0) mi = materialName.FindString(sp.Material);
                    if (mi < 0 && !string.IsNullOrEmpty(sp.Material))
                    {
                        for (int idx = 0; idx < materialName.Items.Count; idx++)
                        {
                            if (materialName.Items[idx].ToString().IndexOf(sp.Material, StringComparison.OrdinalIgnoreCase) >= 0)
                            {
                                mi = idx;
                                break;
                            }
                        }
                    }
                    if (mi >= 0) materialName.SelectedIndex = mi;

                    if (!string.IsNullOrEmpty(sp.CrealityDbId)) MaterialID = sp.CrealityDbId;

                    double w = sp.InitialWeight > 0 ? sp.InitialWeight : sp.RemainingWeight;
                    string wl = w >= 900 ? "1 KG" : (w >= 650 ? "750 G" : (w >= 400 ? "500 G" : "250 G"));
                    int wi = materialWeight.FindStringExact(wl);
                    if (wi >= 0) materialWeight.SelectedIndex = wi;

                    SetActiveSpoolmanSpool(sp.Id, $"{sp.Vendor} {sp.FilamentName} | {Math.Round(sp.RemainingWeight)}g left"); Toast.Show(this, $"Loaded #{sp.Id}: {sp.Vendor} {sp.FilamentName} (#{sp.ColorHex})", Toast.LENGTH_SHORT);
                }
            }
        }

        private void LblAdd_Click(object sender, EventArgs e)
        {
            using (SmDialog dialog = new SmDialog(vendorName.Text, materialName.Text, MaterialColor, GetMaterialIntWeight(MaterialWeight)))
            {
                if (dialog.ShowDialog() == DialogResult.OK)
                {
                    string pType = printerModel.Text;
                    string colorName = dialog.ColorNameResult;
                    if (colorName == String.Empty)
                    {
                        colorName = MaterialColor;
                    }
                    Toast.Show(this, "Adding spool", Toast.LENGTH_SHORT);
                    Task.Run(() => {
                        return SmAddSpool(Settings.GetSetting("SmHost", String.Empty), Settings.GetSetting("SmPort", 7912), MaterialID, MaterialColor, colorName, GetMaterialIntWeight(MaterialWeight), pType, _lastReadTagSerial);
                    }).ContinueWith(t => {
                        this.Invoke((MethodInvoker)delegate {
                            Toast.Show(this, t.Result, Toast.LENGTH_SHORT, t.Result.ToLower().StartsWith("error")); var m = System.Text.RegularExpressions.Regex.Match(t.Result ?? "", @"Spool\s*#(\d+)", System.Text.RegularExpressions.RegexOptions.IgnoreCase); if (m.Success && int.TryParse(m.Groups[1].Value, out int nid)) { _smCache = null; LookupSpoolmanByIdAsync(nid); }
                        });
                    });
                }
            }


        }

        private void BtnAdd_MouseLeave(object sender, EventArgs e)
        {
            toolTip.Hide(btnAdd);
        }

        private void MainForm_FormClosed(object sender, FormClosedEventArgs e)
        {
            try { Environment.Exit(0); } catch { }
        }

        private void PrinterModel_SelectionChangeCommitted(object sender, EventArgs e)
        {
            Settings.SaveSetting("printerType", printerModel.SelectedIndex);
        }

        private void VendorName_SelectedIndexChanged(object sender, EventArgs e)
        {
            try
            {
                materialName.Items.Clear();
                materialName.Items.AddRange(GetMaterialsByBrand(vendorName.Text));
                materialName.SelectedIndex = 0;
            }
            catch { }
        }

        private void MaterialName_SelectedIndexChanged(object sender, EventArgs e)
        {
            try
            {
                MaterialID = GetMaterialID(vendorName.Text, materialName.Items[materialName.SelectedIndex].ToString());
            }
            catch { }
        }

        private void ChkAutoRead_CheckedChanged(object sender, EventArgs e)
        {
            Settings.SaveSetting("AutoRead", chkAutoRead.Checked);
            if (chkAutoRead.Checked)
            {
                chkAutoWrite.Checked = false;
            }
        }

        private void ChkAutoWrite_CheckedChanged(object sender, EventArgs e)
        {
            Settings.SaveSetting("AutoWrite", chkAutoWrite.Checked);
            if (chkAutoWrite.Checked)
            {
                chkAutoRead.Checked = false;
            }
        }


    }

}
