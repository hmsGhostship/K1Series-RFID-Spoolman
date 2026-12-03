static const char indexData[] PROGMEM = R"html(<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>K2 RFID</title>
  <style>
    .btn { background-color: #0047AB; border: none; color: #FFFFFF; padding: 16px 30px; font-size: 16px; cursor: pointer; font-weight: bold; margin: 10px; border-radius: 30px; }
    .btn:hover { background-color: #1976D2; }
    .btn-sm { background-color: #2E7D32; padding: 12px 20px; font-size: 15px; }
    .btn-sm:hover { background-color: #388E3C; }
    svg { fill: #0047AB; background-color: #E0E0E0; border: none; cursor: pointer; }
    svg:hover { fill: #1976D2; }
    body { font-family: arial, sans-serif; background-color: #E0E0E0; margin: 0; }
    label { color: #000000; font-size: 18px; font-weight: bold; }
    .main { padding: 0; position: absolute; top: 0; right: 0; bottom: 0; left: 0; background-color: #E0E0E0; font-size: 16px; font-weight: bold; color: #000000; }
    input[type="color"] { border: 1px solid #000000; background-color: #ffffff; width: 140px; height: 40px; margin: 10px; cursor: pointer; }
    table { border-collapse: collapse; }
    select { height: 40px; width: 140px; padding: 10px; font-size: 16px; margin: 10px; cursor: pointer; }
    .msg { color: #000000; font-size: 16px; font-weight: bold; }
    .errormsg { color: #ff0000; font-size: 16px; font-weight: bold; }
    dialog { padding: 0 !important; border: none; margin: 0; min-width: 100%; min-height: 100%; max-width: 100%; max-height: 100%; background-color: #E0E0E0; }
    td { border: none; text-align: left; padding: 8px; }
    th { border: none; color: white; background-color: #154c79; text-align: center; padding: 8px; }
    input[type="text"] { padding: 10px; font-size: 16px; margin: 2px; border: 1px solid #000000; cursor: pointer; }
    input[type="text"]:invalid { border: 1px solid red; }
    .sm-list { width: 92%; max-width: 460px; max-height: 55vh; overflow-y: auto; background: #fff; border: 1px solid #888; margin: 10px auto; text-align: left; }
    .sm-item { display: flex; align-items: center; padding: 10px; border-bottom: 1px solid #ddd; cursor: pointer; font-size: 14px; font-weight: normal; }
    .sm-item:hover { background-color: #e3f2fd; }
    .sm-swatch { width: 20px; height: 20px; min-width: 20px; border: 1px solid #000; margin-right: 10px; border-radius: 3px; }
    .mode-bar { display: inline-flex; align-items: center; gap: 10px; background: #d0d7de; padding: 6px 14px; border-radius: 25px; margin: 6px 0; }
    .switch { position: relative; display: inline-block; width: 52px; height: 26px; }
    .switch input { opacity: 0; width: 0; height: 0; }
    .slider { position: absolute; cursor: pointer; top: 0; left: 0; right: 0; bottom: 0; background-color: rgb(35, 255, 1); transition: .3s; border-radius: 26px; }
    .slider:before { position: absolute; content: ""; height: 20px; width: 20px; left: 3px; bottom: 3px; background-color: white; transition: .3s; border-radius: 50%; }
    input:checked + .slider { background-color: #ff0000; }
    input:checked + .slider:before { transform: translateX(26px); }
    progress { border-radius: 6px; width: 200px; height: 16px; overflow: hidden; }
    progress::-webkit-progress-bar { background-color: #ffffff; border-radius: 6px; }
    progress::-webkit-progress-value { background-color: #3498db; border-radius: 6px 0 0 6px; }
    #loader { z-index: 1; width: 50px; height: 50px; border: 6px solid #f3f3f3; border-radius: 50%; border-top: 6px solid #3498db; animation: spin 2s linear infinite; }
    @keyframes spin { 0% { transform: rotate(0deg); } 100% { transform: rotate(360deg); } }
  </style>
  <script>
        var filaments, dbVersion, jsonDb, paramStr, smSpools = [];
        var currentMode = "read", setupMode = "read", lastReadSeq = -1, hwPressed = false, modeBusy = false;

    function updateModeUI() {
      const cb = document.getElementById("modeToggle");
      const lbl = document.getElementById("modeLabel");
      const setupLbl = document.getElementById("setupModeLabel");
      if (cb) cb.checked = (setupMode === "write");
      if (setupLbl) {
        setupLbl.innerText = setupMode === "write" ? "WRITE" : "READ";
        setupLbl.style.color = setupMode === "write" ? "#C62828" : "#2E7D32";
      }
      if (lbl) {
        lbl.innerText = "MODE: " + currentMode.toUpperCase() + (hwPressed ? " (BUTTON)" : "");
        lbl.style.color = currentMode === "write" ? "#0047AB" : "#2E7D32";
      }
    }

    function toggleMode() {
      const nextSetupMode = document.getElementById("modeToggle").checked ? "write" : "read";
      setupMode = nextSetupMode;
      if (!hwPressed) currentMode = setupMode;
      modeBusy = true;
      updateModeUI();
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4) {
          modeBusy = false;
          if (this.status == 200) {
            setupMode = this.responseText.trim();
            if (!hwPressed) currentMode = setupMode;
          }
          updateModeUI();
        }
      };
      xhr.open("POST", "/mode", true);
      xhr.setRequestHeader("Content-type", "application/x-www-form-urlencoded");
      xhr.send("mode=" + nextSetupMode);
    }

    function lenToWeight(lenStr) {
      const n = parseInt(lenStr, 10);
      if (isNaN(n)) return "1 KG";
      if (n >= 300) return "1 KG";
      if (n >= 220) return "750 G";
      if (n >= 180) return "600 G";
      if (n >= 120) return "500 G";
      return "250 G";
    }

    async function saveSpoolmanEntryToEspDb(matId, vendor, fName, fil) {
      if (!jsonDb) return;
      try {
        const dbObj = JSON.parse(jsonDb);
        if (!dbObj.result || !Array.isArray(dbObj.result.list)) return;
        // Prüfen, ob ID inzwischen doch schon existiert
        if (dbObj.result.list.some(x => x && x.base && String(x.base.id) === matId)) return;

        const matType = fil.material || "PLA";
        const dia = fil.diameter ? String(fil.diameter) : "1.75";
        const nTemp = fil.settings_extruder_temp ? String(fil.settings_extruder_temp) : "210";
        const bTemp = fil.settings_bed_temp ? String(fil.settings_bed_temp) : "55";
        const dens = fil.density ? String(fil.density) : "1.24";

        dbObj.result.list.push({
          base: {
            id: matId,
            brand: vendor,
            name: fName,
            meterialType: matType,
            diameter: dia
          },
          kvParam: {
            nozzle_temperature: nTemp,
            hot_plate_temp: bTemp,
            filament_density: dens
          }
        });

        const updatedJson = JSON.stringify(dbObj);
        jsonDb = updatedJson;
        loadVendors();
        document.getElementById("materialBrand").value = vendor;
        change_types();
        document.getElementById("materialType").value = matId;

        // Offline-Display-Liste (/idmap.txt) sofort aktualisieren
        pushIdMapToEsp(updatedJson);

        // Komprimierte Datenbank (/matdb.gz) lautlos auf dem ESP32 speichern
        const compressed = await compress(new TextEncoder().encode(updatedJson));
        const formData = new FormData();
        formData.append('sync', '1');
        formData.append('dbfile', new Blob([new Uint8Array(compressed)], { type: 'application/octet-stream' }), 'material_database.json');
        await fetch('/updatedb.html', { method: 'POST', body: formData });
      } catch (e) {}
    }

    async function lookupSpoolmanFallback(matId, colorHex, msgEl) {
      const smHost = document.getElementById("spoolman_host").value.trim();
      if (!smHost) return;
      try {
        const res = await fetch("/spoolman");
        if (!res.ok) return;
        const arr = await res.json();
        const targetHex = colorHex.replace("#", "").toUpperCase();
        let best = null;
        for (const sp of arr) {
          if (sp.archived === true) continue;
          const fil = sp.filament || {};
          const com = (sp.comment || "") + " " + (fil.comment || "");
          const m = com.match(/(?:Creality\s*DB\s*ID|id)\s*[:=#]\s*(\d{5})/i);
          if (m && m[1] === matId) {
            best = sp;
            const spHex = ((fil.color_hex || "") + "").trim().replace(/^#/, "").toUpperCase();
            if (spHex === targetHex) break;
          }
        }
        if (best) {
          const fil = best.filament || {};
          const vendor = (fil.vendor && fil.vendor.name) ? fil.vendor.name : "Generic";
          const fName = fil.name || fil.material || ("ID " + matId);
          const brandSel = document.getElementById("materialBrand");
          if (!Array.from(brandSel.options).some(o => o.value === vendor)) {
            const opt = document.createElement("option");
            opt.value = vendor; opt.text = vendor;
            brandSel.add(opt);
          }
          brandSel.value = vendor;
          document.getElementById("types").innerHTML = "<select name=\"materialType\" id=\"materialType\"><option value=\"" + matId + "\">" + fName + "</option></select>";
          const rem = Math.round(best.remaining_weight || 0);
          msgEl.innerHTML = "<label class=\"msg\" style=\"color:#2E7D32;\">Spoolman #" + best.id + ": " + vendor + " - " + fName + " (" + rem + "g) [Saved to DB]</label>";
          syncDisplayToEsp(vendor, fName + " (" + matId + ")", document.getElementById("materialWeight").value, colorHex, "Spoolman #" + best.id);
          await saveSpoolmanEntryToEspDb(matId, vendor, fName, fil);
        }
      } catch (e) {}
    }

    function syncDisplayToEsp(brand, typeWithId, size, colorHex, msg) {
      var xhr = new XMLHttpRequest();
      xhr.open("POST", "/display", true);
      xhr.setRequestHeader("Content-type", "application/x-www-form-urlencoded");
      xhr.send("brand=" + encodeURIComponent(brand)
        + "&type=" + encodeURIComponent(typeWithId)
        + "&size=" + encodeURIComponent(size)
        + "&color=" + encodeURIComponent(colorHex.replace("#", ""))
        + "&msg=" + encodeURIComponent(msg));
    }

    function applyReadTag(raw, status) {
      const msgEl = document.getElementById("message");
      if (status !== "OK" || !raw || raw.length < 28) {
        msgEl.innerHTML = "<label class=\"errormsg\">Tag read failed (" + (status || "INVALID") + ")</label>";
        return;
      }
      const matId = raw.substring(12, 17);
      const colorHex = "#" + raw.substring(18, 24);
      const lenStr = raw.substring(24, 28);
      document.getElementById("materialColor").value = /^#[0-9A-Fa-f]{6}$/.test(colorHex) ? colorHex : "#0000FF";
      document.getElementById("materialWeight").value = lenToWeight(lenStr);

      let found = false;
      if (jsonDb) {
        try {
          const list = JSON.parse(jsonDb).result.list || [];
          for (const item of list) {
            if (item && item.base && String(item.base.id) === matId) {
              document.getElementById("materialBrand").value = item.base.brand;
              change_types();
              document.getElementById("materialType").value = String(item.base.id);
              msgEl.innerHTML = "<label class=\"msg\" style=\"color:#2E7D32;\">Read: " + item.base.brand + " - " + item.base.name + "</label>";
              found = true;
              syncDisplayToEsp(item.base.brand, item.base.name + " (" + matId + ")", lenToWeight(lenStr), colorHex, "Read: " + item.base.name);
              break;
            }
          }
        } catch (e) {}
      }
      if (!found) {
        const brandSel = document.getElementById("materialBrand");
        if (!Array.from(brandSel.options).some(o => o.value === "Unknown")) {
          const opt = document.createElement("option");
          opt.value = "Unknown"; opt.text = "Unknown";
          brandSel.add(opt);
        }
        brandSel.value = "Unknown";
        document.getElementById("types").innerHTML = "<select name=\"materialType\" id=\"materialType\"><option value=\"" + matId + "\">Unknown (ID: " + matId + ")</option></select>";
        msgEl.innerHTML = "<label class=\"errormsg\">Unknown material in DB (ID: " + matId + ") - checking Spoolman...</label>";
        lookupSpoolmanFallback(matId, colorHex, msgEl);
      }
    }

    function pollMode() {
      if (modeBusy) return;
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4 && this.status == 200 && !modeBusy) {
          try {
            const st = JSON.parse(this.responseText);
            hwPressed = !!st.hwPressed;
            if (st.setupMode) setupMode = st.setupMode;
            if (st.mode) currentMode = st.mode;
            updateModeUI();
            const batEl = document.getElementById("batLabel");
            if (batEl) {
              if (typeof st.bat === "number" && st.bat >= 0) {
                batEl.style.display = "inline-block";
                batEl.innerText = "🔋 " + st.bat + "%";
                batEl.style.color = st.bat <= 15 ? "#C62828" : (st.bat <= 30 ? "#EF6C00" : "#1B5E20");
              } else {
                batEl.style.display = "none";
              }
            }

            if (lastReadSeq === -1) {
              lastReadSeq = st.seq || 0;
            } else if ((st.seq || 0) !== lastReadSeq) {
              lastReadSeq = st.seq || 0;
              if (currentMode === "read") applyReadTag(st.data, st.status);
            }
          } catch (e) {}
        }
      };
      xhr.open("GET", "/mode", true);
      xhr.send();
    }

    function initConfig() {
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4 && this.status == 200 && this.responseText.includes("|-|")) {
          var configData = this.responseText.split("|-|");
          var smHost = configData.length > 4 ? configData[4].trim() : "";
          document.getElementById("spoolman_host").value = smHost;
          document.getElementById("smRow").style.display = smHost.length > 0 ? "block" : "none";
          if (configData.length > 3 && configData[3].trim().length > 0) {
            document.getElementById("printer_host").value = configData[3].trim();
            autoSyncPrinterDb();
          }
        }
      };
      xhr.open("GET", "/config", true);
      xhr.send();
    }
      const compress = byteArray => {
      const cs = new CompressionStream('gzip');
      const writer = cs.writable.getWriter();
      writer.write(byteArray);
      writer.close();
      return new Response(cs.readable).arrayBuffer();
    };
    function sendData() {
      document.getElementById("message").innerHTML = "<label class=\"msg\">Saving spool settings...</label>";
      var materialBrand = document.getElementById("materialBrand").value;
      var materialType = document.getElementById("materialType").value;
      var materialWeight = document.getElementById("materialWeight").value;
      var materialColor = document.getElementById("materialColor").value;
      var typeSel = document.getElementById("materialType");
      var materialTypeName = typeSel.options[typeSel.selectedIndex] ? typeSel.options[typeSel.selectedIndex].text : materialType;
      var postdata = "materialBrand=" + encodeURIComponent(materialBrand)
      + "&materialType=" + encodeURIComponent(materialType)
      + "&materialTypeName=" + encodeURIComponent(materialTypeName)
      + "&materialWeight=" + encodeURIComponent(materialWeight)
      + "&materialColor=" + encodeURIComponent(materialColor);
      localStorage.setItem("materialBrand", materialBrand);
      localStorage.setItem("materialType", materialType);
      localStorage.setItem("materialWeight", materialWeight);
      localStorage.setItem("materialColor", materialColor);
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4) {
          document.getElementById("message").innerHTML = this.status == 200
            ? "<label class=\"msg\">Spool settings saved</label>"
            : "<label class=\"errormsg\">Error: " + this.responseText + "</label>";
          setTimeout(function () { document.getElementById("message").innerHTML = "<label class=\"msg\">&nbsp;</label>"; }, 5000);
        }
      };
      xhr.open("POST", "/spooldata", true);
      xhr.setRequestHeader("Content-type", "application/x-www-form-urlencoded");
      xhr.send(postdata);
    }
    function loadFilaments(vendor) {
      if (vendor == "" || vendor == "Unknown") { vendor = "Generic"; }
      const objDb = JSON.parse(jsonDb);
      filaments = "";
      for (let i in objDb.result.list) {
        if (objDb.result.list[i].base.brand == vendor) {
          filaments += "<option value=\"" + objDb.result.list[i].base.id + "\">" + objDb.result.list[i].base.name + "</option>";
        }
      }
    }
    function change_types() {
      var selectedValue = document.getElementById("materialBrand").value;
      loadFilaments(selectedValue);
      document.getElementById("types").innerHTML = "<select name=\"materialType\" id=\"materialType\">" + filaments + "</select>";
    }
    function loadCache() {
      if (localStorage.getItem("materialBrand") == null) {
        loadFilaments("");
        document.getElementById("types").innerHTML = "<select name=\"materialType\" id=\"materialType\">" + filaments + "</select>";
        return;
      }
      document.getElementById("materialBrand").value = localStorage.getItem("materialBrand");
      change_types();
      document.getElementById("materialType").value = localStorage.getItem("materialType");
      document.getElementById("materialWeight").value = localStorage.getItem("materialWeight");
      document.getElementById("materialColor").value = localStorage.getItem("materialColor");
    }
    function clearCache() {
      localStorage.clear();
      document.getElementById("materialBrand").value = "Generic";
      change_types();
      document.getElementById("materialType").value = "00001";
      document.getElementById("materialWeight").value = "1 KG";
      document.getElementById("materialColor").value = "#0000FF";
      sendData();
    }
    function openConf() {
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4 && this.status == 200) {
          if (this.responseText.includes("|-|")) {
            var configData = this.responseText.split("|-|");
            document.getElementById("ap_ssid").value = configData[0];
            document.getElementById("wifi_ssid").value = configData[1];
            document.getElementById("wifi_host").value = configData[2];
            document.getElementById("printer_host").value = configData[3];
            document.getElementById("spoolman_host").value = configData.length > 4 ? configData[4] : "";
          } else {
            document.getElementById("ap_ssid").value = "K2_RFID";
            document.getElementById("wifi_ssid").value = "";
            document.getElementById("wifi_host").value = "k2.local";
          }
          document.getElementById("cDialog").showModal();
          document.activeElement.blur();
        }
      };
      xhr.open("GET", "/config", true);
      xhr.send();
    }
    function saveConf() {
      var postdata = "ap_ssid=" + encodeURIComponent(document.getElementById("ap_ssid").value) + "&ap_pass=" + encodeURIComponent(document.getElementById("ap_pass").value) + "&wifi_ssid=" + encodeURIComponent(document.getElementById("wifi_ssid").value) + "&wifi_pass=" + encodeURIComponent(document.getElementById("wifi_pass").value) + "&wifi_host=" + encodeURIComponent(document.getElementById("wifi_host").value) + "&printer_host=" + encodeURIComponent(document.getElementById("printer_host").value) + "&spoolman_host=" + encodeURIComponent(document.getElementById("spoolman_host").value) + "&submit";
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4 && this.status == 200) {
          dialog.close();
          document.getElementById("message").innerHTML = "<label class=\"msg\">Config settings saved</label>";
          setTimeout(function () { document.getElementById("message").innerHTML = "<label class=\"msg\">&nbsp;</label>"; }, 5000);
        }
      };
      xhr.open("POST", "/config", true);
      xhr.setRequestHeader("Content-type", "application/x-www-form-urlencoded");
      xhr.send(postdata);
    }
    function findNearestColor(hex) {
      hex = hex.replace(/^#/, "");
      const r = parseInt(hex.substr(0, 2), 16) || 0, g = parseInt(hex.substr(2, 2), 16) || 0, b = parseInt(hex.substr(4, 2), 16) || 0;
      const colors = [["Black",0,0,0],["White",255,255,255],["Gray",128,128,128],["Red",255,0,0],["Yellow",255,255,0],["Orange",255,165,0],["Green",0,128,0],["Cyan",0,255,255],["Blue",0,0,255],["Purple",128,0,128],["Pink",255,192,203],["Brown",139,69,19]];
      let best = "Custom", bestDist = 1e9;
      for (const c of colors) { const d = (r-c[1])**2 + (g-c[2])**2 + (b-c[3])**2; if (d < bestDist) { bestDist = d; best = c[0]; } }
      return best;
    }
    function openAddSpoolman() {
      const typeSel = document.getElementById("materialType");
      const hex = document.getElementById("materialColor").value.toUpperCase();
      const wMap = {"1 KG":1000, "750 G":750, "600 G":600, "500 G":500, "250 G":250};
      document.getElementById("smAddVendor").innerText = document.getElementById("materialBrand").value;
      document.getElementById("smAddType").innerText = typeSel.options[typeSel.selectedIndex] ? typeSel.options[typeSel.selectedIndex].text : "";
      document.getElementById("smAddHex").innerText = hex;
      document.getElementById("smAddSwatch").style.backgroundColor = hex;
      document.getElementById("smAddWeight").innerText = (wMap[document.getElementById("materialWeight").value] || 1000) + "g";
      document.getElementById("smColorName").value = "";
      document.getElementById("smColorName").placeholder = findNearestColor(hex);
      document.getElementById("smAddStatus").innerText = "";
      document.getElementById("smAddDialog").showModal();
    }
    function submitAddSpoolman() {
      const matId = document.getElementById("materialType").value;
      const brand = document.getElementById("materialBrand").value;
      const typeSel = document.getElementById("materialType");
      const typeName = typeSel.options[typeSel.selectedIndex] ? typeSel.options[typeSel.selectedIndex].text : "PLA";
      const hex = document.getElementById("materialColor").value.replace("#", "").toUpperCase();
      const wMap = {"1 KG":1000, "750 G":750, "600 G":600, "500 G":500, "250 G":250};
      const grams = wMap[document.getElementById("materialWeight").value] || 1000;
      const colorName = document.getElementById("smColorName").value.trim() || document.getElementById("smColorName").placeholder || hex;
      let mat = "PLA", dia = 1.75, nTemp = 0, bTemp = 0, dens = 0;
      if (jsonDb) {
        try {
          const item = JSON.parse(jsonDb).result.list.find(x => x && x.base && x.base.id == matId);
          if (item && item.base) { mat = item.base.meterialType || "PLA"; dia = parseFloat(item.base.diameter) || 1.75; }
          if (item && item.kvParam) { nTemp = parseInt(item.kvParam.nozzle_temperature) || 0; bTemp = parseInt(item.kvParam.hot_plate_temp) || 0; dens = parseFloat(item.kvParam.filament_density) || 0; }
        } catch (e) {}
      }
      const postdata = "vendor=" + encodeURIComponent(brand) + "&filamentName=" + encodeURIComponent(typeName) + "&materialId=" + encodeURIComponent(matId)
        + "&colorHex=" + encodeURIComponent(hex) + "&colorName=" + encodeURIComponent(colorName) + "&weight=" + grams
        + "&material=" + encodeURIComponent(mat) + "&diameter=" + dia + "&nozzleTemp=" + nTemp + "&bedTemp=" + bTemp + "&density=" + dens;
      document.getElementById("btnSmAddSubmit").disabled = true;
      document.getElementById("smAddStatus").innerText = "Adding spool...";
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4) {
          document.getElementById("btnSmAddSubmit").disabled = false;
          if (this.status == 200) {
            document.getElementById("smAddDialog").close();
            document.getElementById("message").innerHTML = "<label class=\"msg\">" + this.responseText + "</label>";
            setTimeout(function () { document.getElementById("message").innerHTML = "<label class=\"msg\">&nbsp;</label>"; }, 5000);
          } else { document.getElementById("smAddStatus").innerHTML = "<span class=\"errormsg\">" + this.responseText + "</span>"; }
        }
      };
      xhr.open("POST", "/spoolman/add", true);
      xhr.setRequestHeader("Content-type", "application/x-www-form-urlencoded");
      xhr.send(postdata);
    }
    function openSpoolman() {
      document.getElementById("smSearch").value = "";
      document.getElementById("smList").innerHTML = "<div class=\"sm-item\">Loading Spoolman spools...</div>";
      document.getElementById("smStatus").innerText = "";
      document.getElementById("smDialog").showModal();
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4) {
          if (this.status == 200) {
            try {
              const arr = JSON.parse(this.responseText);
              smSpools = [];
              for (const sp of arr) {
                if (sp.archived === true) continue;
                const fil = sp.filament || {};
                const com = (sp.comment || "") + " " + (fil.comment || "");
                const m = com.match(/(?:Creality\s*DB\s*ID|id)\s*[:=#]\s*(\d{5})/i);
                let hex = ((fil.color_hex || "FFFFFF") + "").trim().replace(/^#/, "").toUpperCase();
                if (hex.length !== 6) hex = "FFFFFF";
                smSpools.push({ id: sp.id || 0, vendor: (fil.vendor && fil.vendor.name) ? fil.vendor.name : "Generic", material: fil.material || "PLA", filamentName: fil.name || "PLA", colorHex: hex, initialWeight: sp.initial_weight || 1000, remainingWeight: sp.remaining_weight || 1000, crealityDbId: m ? m[1] : "" });
              }
              smSpools.sort((a, b) => a.id - b.id);
              filterSpoolman();
              document.getElementById("smStatus").innerText = smSpools.length + " spool(s) loaded.";
            } catch (e) { document.getElementById("smList").innerHTML = "<div class=\"sm-item\">Error parsing response</div>"; }
          } else { document.getElementById("smList").innerHTML = "<div class=\"sm-item\">HTTP Error " + this.status + "</div>"; }
        }
      };
      xhr.open("GET", "/spoolman", true);
      xhr.send();
    }
    function filterSpoolman() {
      const q = document.getElementById("smSearch").value.trim().toLowerCase();
      const listEl = document.getElementById("smList"); listEl.innerHTML = "";
      for (let idx = 0; idx < smSpools.length; idx++) {
        const it = smSpools[idx];
        const label = "#" + it.id + " " + it.vendor + " - " + it.filamentName + " (" + it.material + ") #" + it.colorHex + " (" + Math.round(it.remainingWeight) + "g)" + (it.crealityDbId ? " [ID:" + it.crealityDbId + "]" : "");
        if (!q || label.toLowerCase().includes(q)) {
          const row = document.createElement("div"); row.className = "sm-item"; row.onclick = function () { applySpoolman(idx); };
          const sw = document.createElement("div"); sw.className = "sm-swatch"; sw.style.backgroundColor = "#" + it.colorHex;
          const txt = document.createElement("div"); txt.innerText = label;
          row.appendChild(sw); row.appendChild(txt); listEl.appendChild(row);
        }
      }
      if (listEl.innerHTML === "") listEl.innerHTML = "<div class=\"sm-item\">No matching spools</div>";
    }
        function applySpoolman(idx) {
      const sp = smSpools[idx]; if (!sp) return;
      const brandSel = document.getElementById("materialBrand"); let matched = false;
      if (jsonDb && sp.crealityDbId) {
        const list = JSON.parse(jsonDb).result.list || [];
        for (const item of list) {
          if (item && item.base && String(item.base.id) === sp.crealityDbId) {
            brandSel.value = item.base.brand;
            change_types();
            document.getElementById("materialType").value = String(item.base.id);
            matched = true;
            break;
          }
        }
      }
      if (!matched && sp.crealityDbId) {
        // Neue ID aus Spoolman direkt übernehmen & in ESP32-DB speichern
        if (!Array.from(brandSel.options).some(o => o.value === sp.vendor)) {
          const opt = document.createElement("option");
          opt.value = sp.vendor; opt.text = sp.vendor;
          brandSel.add(opt);
        }
        brandSel.value = sp.vendor;
        document.getElementById("types").innerHTML = "<select name=\"materialType\" id=\"materialType\"><option value=\"" + sp.crealityDbId + "\">" + sp.filamentName + "</option></select>";
        saveSpoolmanEntryToEspDb(sp.crealityDbId, sp.vendor, sp.filamentName, { material: sp.material });
        matched = true;
      }
      if (!matched) {
        let targetBrand = "Generic";
        for (let i = 0; i < brandSel.options.length; i++) { if (brandSel.options[i].value.toLowerCase() === sp.vendor.toLowerCase()) { targetBrand = brandSel.options[i].value; break; } }
        brandSel.value = targetBrand; change_types();
        const typeSel = document.getElementById("materialType"); let typeMatched = false;
        const cands = [sp.filamentName.toLowerCase(), sp.material.toLowerCase()];
        for (const c of cands) { for (let i = 0; i < typeSel.options.length; i++) { if (typeSel.options[i].text.toLowerCase() === c) { typeSel.selectedIndex = i; typeMatched = true; break; } } if (typeMatched) break; }
        if (!typeMatched) { for (const c of cands) { for (let i = 0; i < typeSel.options.length; i++) { if (typeSel.options[i].text.toLowerCase().includes(c)) { typeSel.selectedIndex = i; typeMatched = true; break; } } if (typeMatched) break; } }
      }
      document.getElementById("materialColor").value = "#" + sp.colorHex;
      const w = sp.initialWeight > 0 ? sp.initialWeight : sp.remainingWeight;
      document.getElementById("materialWeight").value = w >= 900 ? "1 KG" : (w >= 650 ? "750 G" : (w >= 400 ? "500 G" : "250 G"));
      document.getElementById("smDialog").close();
      document.getElementById("message").innerHTML = "<label class=\"msg\">Loaded #" + sp.id + ": " + sp.vendor + " " + sp.filamentName + "</label>";
      setTimeout(function () { document.getElementById("message").innerHTML = "<label class=\"msg\">&nbsp;</label>"; }, 5000);
    }
    function loadVendors() {
      try {
        const objDb = JSON.parse(jsonDb);
        let vendors = "";
        const seenBrands = new Set();
        for (const item of objDb.result.list) {
          if (item && item.base && item.base.brand && !seenBrands.has(item.base.brand)) {
            vendors += "<option value=\"" + item.base.brand + "\">" + item.base.brand + "</option>";
            seenBrands.add(item.base.brand);
          }
        }
        document.getElementById("brands").innerHTML = "<select name=\"materialBrand\" id=\"materialBrand\" onchange=\"change_types()\">" + vendors + "</select>";
      } catch (error) {
        document.getElementById("brands").innerHTML = "<select name=\"materialBrand\" id=\"materialBrand\" onchange=\"change_types()\"><option value=\"Generic\">Generic</option><option value=\"Creality\">Creality</option></select>";
      }
    }
        function pushIdMapToEsp(dbText) {
      try {
        const list = JSON.parse(dbText).result.list || [];
        let lines = [];
        for (const item of list) {
          if (item && item.base && item.base.id) {
            lines.push(String(item.base.id) + "|" + (item.base.brand || "Generic") + "|" + (item.base.name || "PLA"));
          }
        }
        const payload = lines.join("\n");
        const mapSig = String(lines.length) + "_" + payload.length;

        var xhr = new XMLHttpRequest();
        xhr.onreadystatechange = function () {
          if (this.readyState == 4 && this.status == 200) {
            localStorage.setItem("lastIdMapSig", mapSig);
          }
        };
        xhr.open("POST", "/idmap", true);
        xhr.setRequestHeader("Content-type", "application/x-www-form-urlencoded");
        xhr.send("map=" + encodeURIComponent(payload));
      } catch (e) {}
    }
    function loadDb() {
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4 && this.status == 200) {
          if (this.responseText.includes('"kvParam":')) {
            jsonDb = this.responseText;
            dbVersion = JSON.parse(jsonDb).result.version;
            loadVendors();
            loadCache();
            pushIdMapToEsp(jsonDb);
          } else {
            document.getElementById("message").innerHTML = "<label class=\"errormsg\">Error: failed to load material_database.json</label>";
          }
        }
      };
      xhr.open("GET", "/material_database.json", true);
      xhr.send();
    }
    function loadParam() {
      var matID = document.getElementById("materialType").value;
      const objDb = JSON.parse(jsonDb);
      for (let i in objDb.result.list) {
        if (objDb.result.list[i].base.id == matID) {
          paramStr = "<tr><td></td><td><br><label style=\"display: block;text-align: right;\"><svg xmlns=\"http://w3.org\" height=\"32px\" viewBox=\"0 0 24 24\" width=\"32px\" onClick=\"dialogp.close();\"><path d=\"M0 0h24v24H0z\" fill=\"none\" /><path d=\"M10 20v-6h4v6h5v-8h3L12 3 2 12h3v8z\" /></svg></label></td></tr>";
          paramStr += "<th colspan=\"2\"><b>Filament Type: " + objDb.result.list[i].base.name + "</b></th>";
          for (var key in objDb.result.list[i].kvParam) {
            paramStr += "<tr><td><b>" + key + "</b></td><td width=50px><b>" + objDb.result.list[i].kvParam[key] + "</b></td></tr>";
          }
        }
      }
      paramStr += "</tr>";
      document.getElementById("param").innerHTML = paramStr;
      document.getElementById("pDialog").showModal();
      document.activeElement.blur();
    }
    function loadUpdate() { document.getElementById("uDialog").showModal(); document.activeElement.blur(); }
    function loadDbUpdate() {
      document.getElementById("dDialog").showModal(); document.activeElement.blur();
      const hasPrinter = document.getElementById("printer_host").value.trim().length > 0;
      const hasSpoolman = document.getElementById("spoolman_host").value.trim().length > 0;
      const pBtn = document.getElementById("pupload");
      pBtn.style.display = hasPrinter ? "block" : "none";
      pBtn.value = hasSpoolman ? "Update From Printer (+ Spoolman)" : "Update From Printer";
      document.getElementById("supload").style.display = hasSpoolman ? "block" : "none";
      document.getElementById("dupload").style.display = "none";
      document.getElementById("rbupload").style.display = "block";
      document.getElementById("dselfile").innerHTML = "";
      document.getElementById("dstatus").innerHTML = "";
      document.getElementById("dbtnsel").style.display = "block";
      document.getElementById('dbfile').value = "";
    }
    function formatBytes(bytes) {
      if (bytes == 0) return '0 Bytes';
      var k = 1024, dm = 2, sizes = ['Bytes', 'KB', 'MB', 'GB'], i = Math.floor(Math.log(bytes) / Math.log(k));
      return parseFloat((bytes / Math.pow(k, i)).toFixed(dm)) + ' ' + sizes[i];
    }
    function FileSelected() {
      file = document.getElementById('fwfile').files[document.getElementById('fwfile').files.length - 1];
      if (file.name.toLowerCase().endsWith(".bin")) {
        var r = new FileReader();
        r.onloadend = function (e) {
          if (e.target.readyState === FileReader.DONE) {
            var mb = new Uint8Array(e.target.result);
            if (parseInt(mb) == 233) {
              document.getElementById("selfile").innerHTML = "File: " + file.name + "<br>Size: " + formatBytes(file.size) + "<br>Magic byte: 0xE9";
              document.getElementById("upload").style.display = "block";
            } else {
              document.getElementById("selfile").innerHTML = "<font color='#df3840'>Invalid firmware file (Magic byte wrong)</font>";
              document.getElementById("upload").style.display = "none";
            }
          }
        };
        r.readAsArrayBuffer(file.slice(0, 1));
      } else {
        document.getElementById("selfile").innerHTML = "<font color='#df3840'>File should be a .bin file</font>";
        document.getElementById("upload").style.display = "none";
      }
    }
    function DbFileSelected() {
      file = document.getElementById('dbfile').files[document.getElementById('dbfile').files.length - 1];
      if (file.name.toLowerCase() == "material_database.json") {
        document.getElementById("dselfile").innerHTML = "File: " + file.name + "<br>Size: " + formatBytes(file.size);
        document.getElementById("dupload").style.display = "block";
        document.getElementById("pupload").style.display = "none";
      } else {
        document.getElementById("dselfile").innerHTML = "<font color='#df3840'>File should be material_database.json</font>";
        document.getElementById("dupload").style.display = "none";
      }
    }
    function uploadFile() {
      document.getElementById("upload").style.display = "none";
      document.getElementById("btnsel").style.display = "none";
      document.getElementById("status").innerHTML = "<br><progress max='100' value='0'>0%</progress><br><br>Uploading firmware file";
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState === XMLHttpRequest.DONE) {
          document.getElementById("status").innerHTML = this.status === 200 ? this.responseText : "<font color='#df3840'>HTTP Error</font>";
          setTimeout(redirect, 8000);
        }
      };
      xhr.upload.onprogress = function (e) {
        var p = Math.ceil((e.loaded / e.total) * 100);
        document.getElementById("status").innerHTML = "<br><progress max='100' value='" + p + "'>" + p + "%</progress><br><br>Uploading firmware file";
      };
      xhr.upload.onloadend = function () { document.getElementById("status").innerHTML = "<div id='loader'></div><br>Updating firmware, Please wait."; };
      xhr.open("POST", "/update.html", true);
      var formData = new FormData(); formData.append("fwfile", file); xhr.send(formData);
    }
    function uploadDb() {
      document.getElementById("dupload").style.display = "none";
      document.getElementById("dbtnsel").style.display = "none";
      document.getElementById("dstatus").innerHTML = "<br><progress max='100' value='0'>0%</progress><br><br>Uploading database file";
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState === XMLHttpRequest.DONE) {
          document.getElementById("dstatus").innerHTML = this.status === 200 ? this.responseText : "<font color='#df3840'>HTTP Error</font>";
          setTimeout(redirect, 8000);
        }
      };
      xhr.upload.onprogress = function (e) {
        var p = Math.ceil((e.loaded / e.total) * 100);
        document.getElementById("dstatus").innerHTML = "<br><progress max='100' value='" + p + "'>" + p + "%</progress><br><br>Uploading database file";
      };
      xhr.upload.onloadend = function () { document.getElementById("dstatus").innerHTML = "<div id='loader'></div><br>Updating database, Please wait."; };
      xhr.open("POST", "/updatedb.html", true);
      let read = new FileReader();
      read.readAsArrayBuffer(file);
      read.onloadend = function () {
        Promise.resolve(read.result).then(v => compress(v)).then(v => {
          var formData = new FormData();
          formData.append('dbfile', new Blob([new Uint8Array(v)], { type: 'application/octet-stream' }), file.name);
          xhr.send(formData);
        });
      };
    }
    function downloadDb() {
      var xhr = new XMLHttpRequest();
      return new Promise(resolve => {
        xhr.onreadystatechange = function () {
          if (this.readyState === XMLHttpRequest.DONE) resolve(xhr.status === 200 ? xhr.responseText : "");
        };
        let host = document.getElementById("printer_host").value.trim().replace(/^https?:\/\//, "").replace(/\/+$/, "");
        if (host && !host.includes(":")) host += ":8088";
        xhr.open('GET', 'http://' + host + '/api/export');
        xhr.timeout = 5000;
        xhr.send();
      });
    }
        async function mergeSpoolmanIntoDbString(baseJsonStr) {
      const smHost = document.getElementById("spoolman_host").value.trim();
      if (!smHost) return { json: baseJsonStr, added: 0 };
      try {
        const res = await fetch("/spoolman");
        if (!res.ok) return { json: baseJsonStr, added: 0 };
        const arr = await res.json();
        const dbObj = JSON.parse(baseJsonStr);
        if (!dbObj.result || !Array.isArray(dbObj.result.list)) return { json: baseJsonStr, added: 0 };

        let added = 0;
        for (const sp of arr) {
          if (sp.archived === true) continue;
          const fil = sp.filament || {};
          const com = (sp.comment || "") + " " + (fil.comment || "");
          const m = com.match(/(?:Creality\s*DB\s*ID|id)\s*[:=#]\s*(\d{5})/i);
          if (!m) continue;
          const matId = m[1];
          if (dbObj.result.list.some(x => x && x.base && String(x.base.id) === matId)) continue;

          const vendor = (fil.vendor && fil.vendor.name) ? fil.vendor.name : "Generic";
          const fName = fil.name || fil.material || ("ID " + matId);
          dbObj.result.list.push({
            base: {
              id: matId,
              brand: vendor,
              name: fName,
              meterialType: fil.material || "PLA",
              diameter: fil.diameter ? String(fil.diameter) : "1.75"
            },
            kvParam: {
              nozzle_temperature: fil.settings_extruder_temp ? String(fil.settings_extruder_temp) : "210",
              hot_plate_temp: fil.settings_bed_temp ? String(fil.settings_bed_temp) : "55",
              filament_density: fil.density ? String(fil.density) : "1.24"
            }
          });
          added++;
        }
        return { json: JSON.stringify(dbObj), added: added };
      } catch (e) {
        return { json: baseJsonStr, added: 0 };
      }
    }
          const uploadDbFromPrinter = async () => {
      const res = await downloadDb();
      if (res.length > 0) {
        document.getElementById("dupload").style.display = "none";
        document.getElementById("dbtnsel").style.display = "none";
        document.getElementById("pupload").style.display = "none";
        document.getElementById("supload").style.display = "none";
        document.getElementById("rbupload").style.display = "none";
        document.getElementById("dstatus").innerHTML = "<div id='loader'></div><br>Merging Printer & Spoolman DB...";

        const merged = await mergeSpoolmanIntoDbString(res);
        pushIdMapToEsp(merged.json);

        var xhr = new XMLHttpRequest();
        xhr.onreadystatechange = function () {
          if (this.readyState === XMLHttpRequest.DONE) {
            if (this.status === 200) {
              localStorage.removeItem("lastSyncedDbSig");
              document.getElementById("dstatus").innerHTML = "Printer DB updated (+" + merged.added + " from Spoolman)!";
              setTimeout(redirect, 1500);
            } else {
              document.getElementById("pupload").style.display = "block";
              document.getElementById("supload").style.display = document.getElementById("spoolman_host").value.length > 0 ? "block" : "none";
              document.getElementById("rbupload").style.display = "block";
              document.getElementById("dstatus").innerHTML = "<font color='#df3840'>HTTP Error</font>";
            }
          }
        };
        xhr.open("POST", "/updatedb.html", true);
        Promise.resolve(new TextEncoder().encode(merged.json)).then(v => compress(v)).then(v => {
          var formData = new FormData();
          formData.append('dbfile', new Blob([new Uint8Array(v)], { type: 'application/octet-stream' }), 'material_database.json');
          xhr.send(formData);
        });
      } else {
        document.getElementById("dstatus").innerHTML = "<font color='#df3840'>Error downloading file from printer</font>";
      }
    };

    async function autoSyncPrinterDb() {
      const pHost = document.getElementById("printer_host").value.trim();
      if (!pHost) return;
      try {
        const res = await downloadDb();
        if (!res || !res.includes('"kvParam":')) return;
        const newVer = JSON.parse(res).result.version;
        const sig = newVer + "_" + res.length;
        if (localStorage.getItem("lastSyncedDbSig") === sig) return;

        const merged = await mergeSpoolmanIntoDbString(res);
        const compressed = await compress(new TextEncoder().encode(merged.json));
        const formData = new FormData();
        formData.append('sync', '1');
        formData.append('dbfile', new Blob([new Uint8Array(compressed)], { type: 'application/octet-stream' }), 'material_database.json');
        const upRes = await fetch('/updatedb.html', { method: 'POST', body: formData });
        if (upRes.ok) {
          localStorage.setItem("lastSyncedDbSig", sig);
          jsonDb = merged.json;
          dbVersion = newVer;
          loadVendors();
          loadCache();
          pushIdMapToEsp(merged.json);
          document.getElementById("message").innerHTML = "<label class=\"msg\" style=\"color:#2E7D32;\">Printer + Spoolman DB synced (v" + newVer + ", +" + merged.added + ")</label>";
          setTimeout(() => { document.getElementById("message").innerHTML = "<label class=\"msg\">&nbsp;</label>"; }, 4000);
        }
      } catch (e) {}
    }

    function resetDb() {
      document.getElementById("dupload").style.display = "none";
      document.getElementById("dbtnsel").style.display = "none";
      document.getElementById("pupload").style.display = "none";
      document.getElementById("rbupload").style.display = "none";
      document.getElementById("dstatus").innerHTML = "<div id='loader'></div><br>Resetting database...";
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState === XMLHttpRequest.DONE) {
          if (this.status === 200) {
            localStorage.removeItem("lastSyncedDbSig");
            localStorage.removeItem("lastIdMapSig");
            document.getElementById("dstatus").innerHTML = this.responseText;
            setTimeout(redirect, 1500);
          } else {
            document.getElementById("dstatus").innerHTML = "<font color='#df3840'>HTTP Error</font>";
          }
        }
      };
      xhr.open("POST", "/resetdb", true);
      xhr.send();
    }
    
      const uploadDbFromSpoolman = async () => {
      document.getElementById("dupload").style.display = "none";
      document.getElementById("dbtnsel").style.display = "none";
      document.getElementById("pupload").style.display = "none";
      document.getElementById("supload").style.display = "none";
      document.getElementById("rbupload").style.display = "none";
      document.getElementById("dstatus").innerHTML = "<div id='loader'></div><br>Syncing from Spoolman...";
      try {
        const merged = await mergeSpoolmanIntoDbString(jsonDb);
        pushIdMapToEsp(merged.json);
        const compressed = await compress(new TextEncoder().encode(merged.json));
        const formData = new FormData();
        formData.append('sync', '1');
        formData.append('dbfile', new Blob([new Uint8Array(compressed)], { type: 'application/octet-stream' }), 'material_database.json');
        const upRes = await fetch('/updatedb.html', { method: 'POST', body: formData });
        if (!upRes.ok) throw new Error("Save failed");

        document.getElementById("dstatus").innerHTML = "Spoolman sync complete (" + merged.added + " new item(s) added)!";
        setTimeout(redirect, 1500);
      } catch (e) {
        document.getElementById("supload").style.display = "block";
        document.getElementById("rbupload").style.display = "block";
        document.getElementById("dstatus").innerHTML = "<font color='#df3840'>Error syncing from Spoolman</font>";
      }
    };

    function redirect() { window.location.href = "/"; }
    window.addEventListener("DOMContentLoaded", function () {
      loadDb();
      initConfig();
      setTimeout(function () {
        pollMode();
        setInterval(pollMode, 800);
      }, 2000);
    });
  </script>
</head>
<body>
  <center>
    <div class="main">
      <table>
        <tr>
          <td><br><label style="display:block;text-align:left;"><svg xmlns="http://w3.org" height="32px" viewBox="0 0 24 24" width="32px" onClick="loadParam();"><path d="M0 0h24v24H0V0z" fill="none"/><path d="M11 7h2v2h-2zm0 4h2v6h-2zm1-9C6.48 2 2 6.48 2 12s4.48 10 10 10 10-4.48 10-10S17.52 2 12 2zm0 18c-4.41 0-8-3.59-8-8s3.59-8 8-8 8 3.59 8 8-3.59 8-8 8z"/></svg></label></td>
          <td><br><label style="display:block;text-align:right;"><svg xmlns="http://w3.org" height="32px" viewBox="0 0 24 24" width="32px" onClick="openConf();"><path d="M0,0h24v24H0V0z" fill="none"/><path d="M19.14,12.94c0.04-0.3,0.06-0.61,0.06-0.94c0-0.32-0.02-0.64-0.07-0.94l2.03-1.58c0.18-0.14,0.23-0.41,0.12-0.61l-1.92-3.32c-0.12-0.22-0.37-0.29-0.59-0.22l-2.39,0.96c-0.5-0.38-1.03-0.7-1.62-0.94L14.4,2.81c-0.04-0.24-0.24-0.41-0.48-0.41h-3.84c-0.24,0-0.43,0.17-0.47,0.41L9.25,5.35C8.66,5.59,8.12,5.92,7.63,6.29L5.24,5.33c-0.22-0.08-0.47,0-0.59,0.22L2.74,8.87C2.62,9.08,2.66,9.34,2.86,9.48l2.03,1.58C4.84,11.36,4.8,11.69,4.8,12s0.02,0.64,0.07,0.94l-2.03,1.58c-0.18,0.14-0.23,0.41-0.12,0.61l1.92,3.32c0.12,0.22,0.37,0.29,0.59,0.22l2.39-0.96c0.5,0.38,1.03,0.7,1.62,0.94l0.36,2.54c0.05,0.24,0.24,0.41,0.48,0.41h3.84c0.24,0,0.44-0.17,0.47-0.41l0.36-2.54c0.59-0.24,1.13-0.56,1.62-0.94l2.39,0.96c0.22,0.08,0.47,0,0.59-0.22l1.92-3.32c0.12-0.22,0.07-0.47-0.12-0.61L19.14,12.94z M12,15.6c-1.98,0-3.6-1.62-3.6-3.6s1.62-3.6,3.6-3.6s3.6,1.62,3.6,3.6S13.98,15.6,12,15.6z"/></svg></label></td>
        </tr>
        <tr>
          <td colspan="2" style="text-align:center;">
            <div class="mode-bar">
              <span id="modeLabel" style="color:#2E7D32;">MODE: READ</span>
              <span id="batLabel" style="display:none; font-size:14px; padding:2px 8px; border-radius:12px; background:#b8c2cc; color:#000;"></span>
            </div>
          </td>
        </tr>
        <tr><td><b>Filament Brand:</b></td><td><div class="brands" id="brands"><select name="materialBrand" id="materialBrand"></select></div></td></tr>
        <tr><td><b>Filament Type:</b></td><td><div class="types" id="types"><select name="materialType" id="materialType"></select></div></td></tr>
        <tr>
          <td><b>Spool Size:</b></td>
          <td>
            <select name="materialWeight" id="materialWeight">
              <option value="1 KG">1 KG</option>
              <option value="750 G">750 G</option>
              <option value="600 G">600 G</option>
              <option value="500 G">500 G</option>
              <option value="250 G">250 G</option>
            </select>
          </td>
        </tr>
        <tr>
          <td><b>Filament Color:</b></td>
          <td>
            <input name="materialColor" id="materialColor" type="color" value="#0000FF" list="commonColors" />
            <datalist id="commonColors">
              <option value="#1200F6" /><option value="#3894E1" /><option value="#FEFF01" /><option value="#F8D531" /><option value="#F38E24" />
              <option value="#52D048" /><option value="#00FEBE" /><option value="#B700F3" /><option value="#EE301A" /><option value="#FA5959" />
              <option value="#FFFFFF" /><option value="#D8D8D8" /><option value="#4C4C4C" /><option value="#782543" /><option value="#000000" />
            </datalist>
          </td>
        </tr>
      </table>
      <br>
      <div id="message"><label class="msg">&nbsp;</label></div>
      <br>
      <input type="submit" class="btn" value="Reset" onClick="clearCache()">
      <input id="applyBtn" type="submit" class="btn" value="Apply" onClick="sendData()">
      <div id="smRow" style="display:none; margin-top:4px;">
        <input type="button" class="btn" style="background-color:#C62828; padding:12px 20px; font-size:15px;" value="Add to Spoolman" onClick="openAddSpoolman()">
        <input type="button" class="btn btn-sm" value="Load from Spoolman" onClick="openSpoolman()">
      </div>
    </div>
  </center>
  <dialog id="smAddDialog">
    <center>
      <div class="main">
        <table style="width:92%; max-width:400px;">
          <tr>
            <td style="vertical-align:bottom;"><label style="display:block; text-align:left;">Add to Spoolman</label></td>
            <td>
              <div style="display:flex; justify-content:flex-end; padding-top:8px;">
                <div onClick="document.getElementById('smAddDialog').close();" title="Zurück zur Hauptseite" style="cursor:pointer; text-align:center; color:#0047AB;">
                  <svg xmlns="http://w3.org" height="28px" viewBox="0 0 24 24" width="28px"><path d="M0 0h24v24H0z" fill="none"/><path d="M10 20v-6h4v6h5v-8h3L12 3 2 12h3v8z"/></svg>
                  <div style="font-size:11px; margin-top:-4px;">Home</div>
                </div>
              </div>
            </td>
          </tr>
          <tr><td><b>Vendor:</b></td><td id="smAddVendor"></td></tr>
          <tr><td><b>Type:</b></td><td id="smAddType"></td></tr>
          <tr><td><b>Color:</b></td><td><span id="smAddHex"></span><span id="smAddSwatch" class="sm-swatch" style="display:inline-block; vertical-align:middle; margin-left:8px;"></span></td></tr>
          <tr><td><b>Weight:</b></td><td id="smAddWeight"></td></tr>
          <tr><td colspan="2"><br><b>Enter Color Name:</b><br><input type="text" id="smColorName" style="width:92%; margin-top:6px;"></td></tr>
        </table>
        <br><div id="smAddStatus" class="msg"></div><br>
        <input type="button" class="btn" value="Cancel" onClick="document.getElementById('smAddDialog').close();">
        <input type="button" id="btnSmAddSubmit" class="btn" style="background-color:#2E7D32;" value="Submit" onClick="submitAddSpoolman();">
      </div>
    </center>
  </dialog>
  <dialog id="smDialog">
    <center>
      <div class="main">
        <table style="width:92%; max-width:460px;">
          <tr>
            <td><br><label style="display:block; text-align:left;">Load from Spoolman</label></td>
            <td><br><label style="display:block; text-align:right;"><svg xmlns="http://w3.org" height="32px" viewBox="0 0 24 24" width="32px" onClick="document.getElementById('smDialog').close();"><path d="M0 0h24v24H0z" fill="none"/><path d="M10 20v-6h4v6h5v-8h3L12 3 2 12h3v8z"/></svg></label></td>
          </tr>
        </table>
        <input type="text" id="smSearch" placeholder="Search spool..." oninput="filterSpoolman()" style="width:88%; max-width:440px;">
        <div id="smList" class="sm-list"></div>
        <div id="smStatus" class="msg"></div>
      </div>
    </center>
  </dialog>
   <dialog id="cDialog">
    <center>
      <div class="main">
        <table>
          <tr>
            <td colspan="2">
              <div style="display:flex; justify-content:space-between; align-items:center; padding-top:8px; gap:12px;">
                <div class="mode-bar" style="padding:4px 10px; margin:0;" title="Standard-Modus sofort umschalten (ohne Neustart)">
                  <label class="switch">
                    <input type="checkbox" id="modeToggle" onchange="toggleMode()">
                    <span class="slider"></span>
                  </label>
                  <span id="setupModeLabel" style="font-size:13px; color:#2E7D32;">READ</span>
                </div>
                <div style="display:flex; gap:18px;">
                  <div onClick="loadDbUpdate();" title="Datenbank aktualisieren oder zurücksetzen" style="cursor:pointer; text-align:center; color:#0047AB;">
                    <svg xmlns="http://w3.org" height="28px" viewBox="0 0 24 24" width="28px"><path d="M4,7v2c0,0.55-0.45,1-1,1H2v4h1c0.55,0,1,0.45,1,1v2c0,1.65,1.35,3,3,3h3v-2H7c-0.55,0-1-0.45-1-1v-2c0-1.3-0.84-2.42-2-2.83v-0.34C5.16,11.42,6,10.3,6,9V7c0-0.55,0.45-1,1-1h3V4H7C5.35,4,4,5.35,4,7z"/><path d="M21,10c-0.55,0-1-0.45-1-1V7c0-1.65-1.35-3-3-3h-3v2h3c0.55,0,1,0.45,1,1v2c0,1.3,0.84,2.42,2,2.83v0.34c-1.16,0.41-2,1.52-2,2.83v2c0,0.55-0.45,1-1,1h-3v2h3c1.65,0,3-1.35,3-3v-2c0-0.55,0.45-1,1-1h1v-4H21z"/></svg>
                    <div style="font-size:11px; margin-top:-4px;">Database</div>
                  </div>
                  <div onClick="loadUpdate();" title="Firmware-Update (.bin) hochladen" style="cursor:pointer; text-align:center; color:#0047AB;">
                    <svg xmlns="http://w3.org" height="28px" viewBox="0 0 24 24" width="28px"><path d="M14,2H6C4.9,2,4.01,2.9,4.01,4L4,20c0,1.1,0.89,2,1.99,2H18c1.1,0,2-0.9,2-2V8L14,2z M18,20H6V4h7v5h5V20z M8,15.01l1.41,1.41L11,14.84V19h2v-4.16l1.59,1.59L16,15.01L12.01,11L8,15.01z"/></svg>
                    <div style="font-size:11px; margin-top:-4px;">Firmware</div>
                  </div>
                  <div onClick="dialog.close();" title="Zurück zur Hauptseite" style="cursor:pointer; text-align:center; color:#0047AB;">
                    <svg xmlns="http://w3.org" height="28px" viewBox="0 0 24 24" width="28px"><path d="M0 0h24v24H0z" fill="none"/><path d="M10 20v-6h4v6h5v-8h3L12 3 2 12h3v8z"/></svg>
                    <div style="font-size:11px; margin-top:-4px;">Home</div>
                  </div>
                </div>
              </div>
            </td>
          </tr>
          <tr><th colspan="2"><center>Access Point</center></th></tr>
          <tr><td>AP SSID:</td><td><input size="10" maxlength="32" type="text" id="ap_ssid" value="" autocomplete="off"></td></tr>
          <tr><td>AP PASSWORD:</td><td><input size="10" maxlength="63" minlength="8" type="text" id="ap_pass" value="********" autocomplete="off"></td></tr>
          <tr><th colspan="2"><center>Wifi Connection</center></th></tr>
          <tr><td>WIFI SSID:</td><td><input size="10" maxlength="32" type="text" id="wifi_ssid" value="" autocomplete="off"></td></tr>
          <tr><td>WIFI PASSWORD:</td><td><input size="10" maxlength="63" minlength="8" type="text" id="wifi_pass" value="********" autocomplete="off"></td></tr>
          <tr><td>WIFI HOSTNAME:</td><td><input size="10" maxlength="16" type="text" id="wifi_host" value="" autocomplete="off"></td></tr>
          <tr><th colspan="2"><center>Printer</center></th></tr>
          <tr><td>PRINTER HOST/IP:</td><td><input size="10" maxlength="64" type="text" id="printer_host" value="" autocomplete="off"></td></tr>
          <tr><th colspan="2"><center>Spoolman</center></th></tr>
          <tr><td>SPOOLMAN HOST/IP:</td><td><input size="10" maxlength="64" type="text" id="spoolman_host" placeholder="192.168.1.50:7912" value="" autocomplete="off"></td></tr>
        </table>
        <br><input id="savecfg" type="submit" class="btn" value="Save" onClick="saveConf();">
      </div>
    </center>
  </dialog>
  <dialog id="pDialog"><center><table id="param"></table></center></dialog>
  <dialog id="uDialog">
    <center>
      <div class="main">
        <table>
          <tr>
            <td>
              <div style="display:flex; justify-content:flex-end; padding-top:8px;">
                <div onClick="dialogu.close();" title="Zurück zu den Einstellungen" style="cursor:pointer; text-align:center; color:#0047AB;">
                  <svg xmlns="http://w3.org" height="28px" viewBox="0 0 24 24" width="28px"><path d="M0 0h24v24H0z" fill="none"/><path d="M10 20v-6h4v6h5v-8h3L12 3 2 12h3v8z"/></svg>
                  <div style="font-size:11px; margin-top:-4px;">Home</div>
                </div>
              </div>
            </td>
          </tr>
          <tr><th width="300"><center>Firmware Updater</center></th></tr>
          <tr>
            <td>
              <form>
                <center><input id="btnsel" type="button" class="btn" onclick="document.getElementById('fwfile').click()" value="Select file" style="display:block;"></center>
                <p id="selfile"></p>
                <input id="fwfile" type="file" name="fwupdate" size="0" accept=".bin" onChange="FileSelected();" style="width:0; height:0;">
                <center><p id="status"></p><input id="upload" type="button" class="btn" value="Update Firmware" onClick="uploadFile();" style="display:none;"></center>
              </form>
            </td>
          </tr>
        </table>
      </div>
    </center>
  </dialog>
  <dialog id="dDialog">
    <center>
      <div class="main">
        <table>
          <tr>
            <td>
              <div style="display:flex; justify-content:flex-end; padding-top:8px;">
                <div onClick="dialogd.close();" title="Zurück zu den Einstellungen" style="cursor:pointer; text-align:center; color:#0047AB;">
                  <svg xmlns="http://w3.org" height="28px" viewBox="0 0 24 24" width="28px"><path d="M0 0h24v24H0z" fill="none"/><path d="M10 20v-6h4v6h5v-8h3L12 3 2 12h3v8z"/></svg>
                  <div style="font-size:11px; margin-top:-4px;">Home</div>
                </div>
              </div>
            </td>
          </tr>
          <tr><th width="300"><center>Database Updater</center></th></tr>
          <tr>
            <td>
              <form>
                <center><input id="dbtnsel" type="button" class="btn" onclick="document.getElementById('dbfile').click()" value="Select file" style="display:block;"></center>
                <p id="dselfile"></p>
                <input id="dbfile" type="file" name="dbupdate" size="0" accept=".json" onChange="DbFileSelected();" style="width:0; height:0;">
                <center>
                                    <p id="dstatus"></p>
                  <input id="dupload" type="button" class="btn" value="Update Database" onClick="uploadDb();" style="display:none;">
                  <input id="pupload" type="button" class="btn" value="Update From Printer" onClick="uploadDbFromPrinter();" style="display:none;">
                  <input id="supload" type="button" class="btn" style="background-color:#2E7D32;" value="Update From Spoolman" onClick="uploadDbFromSpoolman();" style="display:none;">
                  <input id="rbupload" type="button" class="btn" style="background-color:#C62828;" value="Reset Database" onClick="resetDb();">
                </center>
              </form>
            </td>
          </tr>
        </table>
      </div>
    </center>
  </dialog>
  <script>
    const dialog = document.getElementById("cDialog");
    const dialogp = document.getElementById("pDialog");
    const dialogu = document.getElementById("uDialog");
    const dialogd = document.getElementById("dDialog");
  </script>
</body>
</html>)html";