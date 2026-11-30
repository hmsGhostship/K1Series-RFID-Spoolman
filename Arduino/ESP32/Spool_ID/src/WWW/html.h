static const char indexData[] PROGMEM = R"==(<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>K2 RFID</title>
  <style>
    .btn { background-color: #0047AB; border: none; color: #FFFFFF; padding: 16px 30px; font-size: 16px; cursor: pointer; font-weight: bold; margin: 10px; border-radius: 30px; }
    .btn:hover { background-color: #1976D2; }
    .btn-sm-load { background-color: #2E7D32; padding: 12px 20px; font-size: 15px; }
    .btn-sm-load:hover { background-color: #388E3C; }
    .btn-sm-add { background-color: #C62828; padding: 12px 20px; font-size: 15px; }
    .btn-sm-add:hover { background-color: #D32F2F; }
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
    .sm-list { width: 92%; max-width: 460px; max-height: 55vh; overflow-y: auto; background: #ffffff; border: 1px solid #888; margin: 10px auto; text-align: left; }
    .sm-item { display: flex; align-items: center; padding: 10px; border-bottom: 1px solid #ddd; cursor: pointer; font-size: 14px; font-weight: normal; }
    .sm-item:hover { background-color: #e3f2fd; }
    .sm-swatch { width: 20px; height: 20px; min-width: 20px; border: 1px solid #000; margin-right: 10px; border-radius: 3px; }
    progress { border-radius: 6px; width: 200px; height: 16px; overflow: hidden; }
    progress::-webkit-progress-bar { background-color: #ffffff; border-radius: 6px; }
    progress::-webkit-progress-value { background-color: #3498db; border-radius: 6px 0 0 6px; }
    #loader { z-index: 1; width: 50px; height: 50px; border: 6px solid #f3f3f3; border-radius: 50%; border-top: 6px solid #3498db; animation: spin 2s linear infinite; }
    @keyframes spin { 0% { transform: rotate(0deg); } 100% { transform: rotate(360deg); } }
  </style>
  <script>
    var filaments, dbVersion, jsonDb, paramStr, smSpools = [];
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
      var postdata = "materialType=" + materialType + "&materialWeight=" + materialWeight + "&materialColor=" + materialColor;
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
      if (vendor == "" || !jsonDb) { vendor = "Generic"; }
      if (!jsonDb) { filaments = ""; return; }
      const objDb = JSON.parse(jsonDb);
      filaments = "";
      for (let i in objDb.result.list) {
        const item = objDb.result.list[i];
        if (item && item.base && item.base.brand == vendor) {
          filaments += "<option value=\"" + item.base.id + "\">" + item.base.name + "</option>";
        }
      }
    }
    function change_types() {
      loadFilaments(document.getElementById("materialBrand").value);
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
    function initConfig() {
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4 && this.status == 200 && this.responseText.includes("|-|")) {
          var configData = this.responseText.split("|-|");
          var smHost = configData.length > 4 ? configData[4].trim() : "";
          document.getElementById("spoolman_host").value = smHost;
          document.getElementById("smRow").style.display = smHost.length > 0 ? "block" : "none";
        }
      };
      xhr.open("GET", "/config", true);
      xhr.send();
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
            document.getElementById("spoolman_host").value = "";
          }
          document.getElementById("cDialog").showModal();
          document.activeElement.blur();
        }
      };
      xhr.open("GET", "/config", true);
      xhr.send();
    }
    function saveConf() {
      var postdata = "ap_ssid=" + encodeURIComponent(document.getElementById("ap_ssid").value)
        + "&ap_pass=" + encodeURIComponent(document.getElementById("ap_pass").value)
        + "&wifi_ssid=" + encodeURIComponent(document.getElementById("wifi_ssid").value)
        + "&wifi_pass=" + encodeURIComponent(document.getElementById("wifi_pass").value)
        + "&wifi_host=" + encodeURIComponent(document.getElementById("wifi_host").value)
        + "&printer_host=" + encodeURIComponent(document.getElementById("printer_host").value)
        + "&spoolman_host=" + encodeURIComponent(document.getElementById("spoolman_host").value) + "&submit";
      var xhr = new XMLHttpRequest();
      xhr.onreadystatechange = function () {
        if (this.readyState == 4 && this.status == 200) {
          dialog.close();
          document.getElementById("message").innerHTML = "<label class=\"msg\">Config settings saved, rebooting...</label>";
          setTimeout(redirect, 4000);
        }
      };
      xhr.open("POST", "/config", true);
      xhr.setRequestHeader("Content-type", "application/x-www-form-urlencoded");
      xhr.send(postdata);
    }
