// Translations and language switching for the flasher page (#122).
// Texts live in the HTML in English (fallback without JavaScript); this file replaces them by the
// chosen language. Tokens like {stable} are filled from data-* attributes of the element.
(function () {
  var I18N = {
    en: {
      title: "P1 Smart Meter flasher",
      skip: "Skip to the installer",
      gh: "Source on GitHub",
      "foot.breda": "Visiting address Breda",
      "foot.middelburg": "Visiting address Middelburg",
      "foot.contact": "Contact",
      "foot.phone": "Phone",
      "foot.email": "Email",
      "foot.follow": "Follow us:",
      "foot.powered": "Powered by",
      "foot.photo": 'Photo: <a href="https://unsplash.com/photos/IfmqOuOkaOA">chuttersnap</a> on Unsplash.',
      "foot.font": 'Font: Nunito (<a href="fonts/OFL.txt">SIL Open Font License 1.1</a>).',
      h1: "P1 Smart Meter firmware",
      intro:
        "Flash the newest stable firmware onto a SmartMeter kit with a LOLIN C3 Mini (ESP32-C3) from your browser. Nothing needs to be installed.",
      "hw.h": "Supported hardware",
      "hw.v30": "SmartMeter hardware <strong>v3.0</strong>",
      "hw.v311": "SmartMeter hardware <strong>v3.1.1</strong>",
      "hw.p":
        'Both use the LOLIN C3 Mini. This page installs version <strong>{stable}</strong> (<a href="{releaseUrl}">release page</a>, <a href="firmware/{stable}/release-notes.md">release notes</a>).',
      "browser.h": "Supported browsers",
      "browser.p":
        "Chrome or Edge on a computer, or Chrome on Android (Web Serial is needed). Firefox and Safari do not support it.",
      "browser.none":
        "This browser does not support Web Serial, so the board cannot be flashed from here. Open this page in Chrome or Edge.",
      "install.h": "Install",
      "install.s1": "Take the LOLIN C3 Mini off the circuit board.",
      "install.s2":
        "Connect the LOLIN C3 Mini to the computer or phone with a USB-C cable (a data cable, not charge-only).",
      "install.s3":
        "Put the board in download mode: hold <strong>IO9</strong> (BOOT), press <strong>RST</strong> briefly and release IO9 after about a second. (Alternatively, hold IO9 while plugging in the USB cable.)",
      "install.s4":
        "Click <strong>Install</strong> and choose the serial port of the board. After step 3 the port name may be different, for example &ldquo;USB JTAG/serial debug unit&rdquo;.",
      "install.s5":
        "Wait until the installation is finished. The whole flash is erased, so earlier WiFi and MQTT settings are lost. Press <strong>RST</strong> afterwards to start the firmware.",
      "install.version": "Version",
      "install.stable": "Stable {v}",
      "install.beta": "Beta {v}",
      "install.betawarn":
        "<strong>Beta version.</strong> A beta has not been approved as a release yet. With a bad build the kit may stop working, and then it can only be recovered by flashing it again over USB with this page.",
      "install.button": "Install version {v}",
      "install.unsupported":
        "This browser does not support Web Serial. Use Chrome or Edge.",
      "install.notallowed": "Open this page via https or http://localhost.",
      "fail.h": "Installation fails or no port is listed?",
      "fail.p":
        "For example with &ldquo;Failed to initialize&rdquo;. Repeat step 3 and check the following:",
      "fail.c1": "Use a USB cable that carries data; many cables only charge.",
      "fail.c2":
        "Close other programs or browser tabs that use the serial port, such as a serial monitor or <code>screen</code>.",
      "fail.c3": "Use Chrome or Edge.",
      "fail.c4":
        "On Linux, make sure your user is in the <code>dialout</code> (or <code>uucp</code>) group.",
      "next.h": "After flashing",
      "next.s1":
        "Power the kit (USB-C is recommended for the first configuration).",
      "next.s2":
        "Connect to the WiFi network <code>MNEXT EMON Config</code> with a phone or computer.",
      "next.s3":
        "In the configuration portal, choose your WiFi network and enter its password.",
      "next.s4":
        "Open the web interface of the kit (<code>http://diy_smartmeter.local</code>). The Status tab shows the EMON ID (<code>2026-MNEXT-EMON-V02-&hellip;</code>); the MQTT servers, the baud rate and the update settings are on the Settings tab.",
      "next.s5":
        "If <code>diy_smartmeter.local</code> does not open (for example on Windows without Bonjour or on some Android phones), use the IP address of the kit from your router instead.",
      "lic.h": "Licenses and source",
      "lic.p1":
        "The firmware is licensed under the Apache License 2.0 and contains LGPL-2.1-or-later code from the Arduino core for ESP32 (<code>arduino-esp32</code>).",
      "lic.l1":
        '<a href="licenses/LICENSE.txt">LICENSE</a> (Apache-2.0) and <a href="licenses/NOTICE.txt">NOTICE</a>',
      "lic.l2":
        '<a href="licenses/THIRD-PARTY-LICENSES.md">THIRD-PARTY-LICENSES.md</a>',
      "lic.l3": '<a href="licenses/LGPL-2.1.txt">LGPL-2.1 text</a>',
      "lic.l4":
        '<a href="licenses/components.txt">Components and versions of this build</a>',
      "lic.l5": '<a href="licenses/SOURCE.txt">Source pointer</a>',
      "lic.p2":
        'Source of the installed version: <a href="{sourceUrl}">tag <code>{version}</code></a> of this repository, built with the esp32 core <code>{core}</code>, WiFiManager <code>{wifimanager}</code> and ArduinoJson <code>{arduinojson}</code>. With these the firmware can be rebuilt and relinked with a modified core.',
      "lic.p3":
        "The installer script <code>esp-web-tools</code> 10.0.1 (Apache-2.0) is loaded from unpkg.com.",
    },
    nl: {
      title: "P1 Slimme Meter flasher",
      skip: "Ga direct naar de installatie",
      gh: "Broncode op GitHub",
      "foot.breda": "Bezoekadres Breda",
      "foot.middelburg": "Bezoekadres Middelburg",
      "foot.contact": "Contact",
      "foot.phone": "Telefoon",
      "foot.email": "Email",
      "foot.follow": "Volg ons:",
      "foot.powered": "Powered by",
      "foot.photo": 'Foto: <a href="https://unsplash.com/photos/IfmqOuOkaOA">chuttersnap</a> op Unsplash.',
      "foot.font": 'Lettertype: Nunito (<a href="fonts/OFL.txt">SIL Open Font License 1.1</a>).',
      h1: "P1 Slimme Meter firmware",
      intro:
        "Flash de nieuwste stabiele firmware vanuit je browser op een SmartMeter-kit met een LOLIN C3 Mini (ESP32-C3). Er hoeft niets ge&iuml;nstalleerd te worden.",
      "hw.h": "Ondersteunde hardware",
      "hw.v30": "SmartMeter-hardware <strong>v3.0</strong>",
      "hw.v311": "SmartMeter-hardware <strong>v3.1.1</strong>",
      "hw.p":
        'Beide gebruiken de LOLIN C3 Mini. Deze pagina installeert versie <strong>{stable}</strong> (<a href="{releaseUrl}">releasepagina</a>, <a href="firmware/{stable}/release-notes.md">release notes</a>).',
      "browser.h": "Ondersteunde browsers",
      "browser.p":
        "Chrome of Edge op een computer, of Chrome op Android (Web Serial is nodig). Firefox en Safari ondersteunen dit niet.",
      "browser.none":
        "Deze browser ondersteunt Web Serial niet, dus het board kan hier niet geflasht worden. Open deze pagina in Chrome of Edge.",
      "install.h": "Installeren",
      "install.s1": "Neem de LOLIN C3 Mini van de printplaat af.",
      "install.s2":
        "Sluit de LOLIN C3 Mini met een USB-C-kabel aan op de computer of telefoon (een datakabel, geen kabel die alleen laadt).",
      "install.s3":
        "Zet het board in download-modus: houd <strong>IO9</strong> (BOOT) ingedrukt, druk kort op <strong>RST</strong> en laat IO9 na ongeveer een seconde los. (Het kan ook door IO9 ingedrukt te houden terwijl je de USB-kabel aansluit.)",
      "install.s4":
        "Klik op <strong>Installeren</strong> en kies de seriële poort van het board. Na stap 3 kan de poortnaam anders zijn, bijvoorbeeld &ldquo;USB JTAG/serial debug unit&rdquo;.",
      "install.s5":
        "Wacht tot de installatie klaar is. Het hele flashgeheugen wordt gewist, dus eerdere WiFi- en MQTT-instellingen gaan verloren. Druk daarna op <strong>RST</strong> om de firmware te starten.",
      "install.version": "Versie",
      "install.stable": "Stabiel {v}",
      "install.beta": "Beta {v}",
      "install.betawarn":
        "<strong>Betaversie.</strong> Een beta is nog niet goedgekeurd als release. Bij een foute build kan de kit stoppen met werken en is herstel alleen mogelijk door hem via USB opnieuw te flashen met deze pagina.",
      "install.button": "Installeer versie {v}",
      "install.unsupported":
        "Deze browser ondersteunt Web Serial niet. Gebruik Chrome of Edge.",
      "install.notallowed": "Open deze pagina via https of http://localhost.",
      "fail.h": "Installatie mislukt of geen poort in de lijst?",
      "fail.p":
        "Bijvoorbeeld met &ldquo;Failed to initialize&rdquo;. Herhaal stap 3 en controleer het volgende:",
      "fail.c1":
        "Gebruik een USB-kabel die data doorgeeft; veel kabels laden alleen.",
      "fail.c2":
        "Sluit andere programma&rsquo;s of browsertabs die de seriële poort gebruiken, zoals een seriële monitor of <code>screen</code>.",
      "fail.c3": "Gebruik Chrome of Edge.",
      "fail.c4":
        "Zorg er op Linux voor dat je gebruiker in de groep <code>dialout</code> (of <code>uucp</code>) zit.",
      "next.h": "Na het flashen",
      "next.s1":
        "Zet de kit onder spanning (USB-C wordt aanbevolen voor de eerste configuratie).",
      "next.s2":
        "Verbind met een telefoon of computer met het WiFi-netwerk <code>MNEXT EMON Config</code>.",
      "next.s3":
        "Kies in het configuratieportaal je WiFi-netwerk en vul het wachtwoord in.",
      "next.s4":
        "Open de webinterface van de kit (<code>http://diy_smartmeter.local</code>). Het tabblad Status toont het EMON-ID (<code>2026-MNEXT-EMON-V02-&hellip;</code>); de MQTT-servers, de baudrate en de update-instellingen staan op het tabblad Settings.",
      "next.s5":
        "Opent <code>diy_smartmeter.local</code> niet (bijvoorbeeld op Windows zonder Bonjour of op sommige Android-telefoons), gebruik dan het IP-adres van de kit uit je router.",
      "lic.h": "Licenties en broncode",
      "lic.p1":
        "De firmware valt onder de Apache License 2.0 en bevat LGPL-2.1-of-later code uit de Arduino core voor ESP32 (<code>arduino-esp32</code>).",
      "lic.l1":
        '<a href="licenses/LICENSE.txt">LICENSE</a> (Apache-2.0) en <a href="licenses/NOTICE.txt">NOTICE</a>',
      "lic.l2":
        '<a href="licenses/THIRD-PARTY-LICENSES.md">THIRD-PARTY-LICENSES.md</a>',
      "lic.l3": '<a href="licenses/LGPL-2.1.txt">Tekst van de LGPL-2.1</a>',
      "lic.l4":
        '<a href="licenses/components.txt">Componenten en versies van deze build</a>',
      "lic.l5": '<a href="licenses/SOURCE.txt">Verwijzing naar de broncode</a>',
      "lic.p2":
        'Broncode van de ge&iuml;nstalleerde versie: <a href="{sourceUrl}">tag <code>{version}</code></a> van deze repository, gebouwd met de esp32 core <code>{core}</code>, WiFiManager <code>{wifimanager}</code> en ArduinoJson <code>{arduinojson}</code>. Hiermee kan de firmware opnieuw gebouwd en gelinkt worden met een aangepaste core.',
      "lic.p3":
        "Het installatiescript <code>esp-web-tools</code> 10.0.1 (Apache-2.0) wordt geladen van unpkg.com.",
    },
  };

  if (typeof window === "undefined") {
    module.exports = I18N;
    return;
  }

  function stored() {
    try {
      return localStorage.getItem("lang");
    } catch (e) {
      return null;
    }
  }
  function store(l) {
    try {
      localStorage.setItem("lang", l);
    } catch (e) {
      /* ignore */
    }
  }
  function pick(code) {
    return code && /^nl/i.test(code) ? "nl" : code ? "en" : null;
  }
  function initial() {
    var q = new URLSearchParams(location.search).get("lang");
    if (q && I18N[q.toLowerCase()]) return q.toLowerCase();
    var s = stored();
    if (s && I18N[s]) return s;
    return pick(navigator.language) || "en";
  }

  var lang = initial();

  function t(key, vars, el) {
    var s = I18N[lang][key];
    if (s === undefined) return null;
    return s.replace(/\{(\w+)\}/g, function (m, k) {
      if (vars && vars[k] !== undefined) return vars[k];
      if (el && el.dataset[k] !== undefined) return el.dataset[k];
      return m;
    });
  }

  function render() {
    document.documentElement.lang = lang;
    var title = t("title");
    if (title) document.title = title;
    var nodes = document.querySelectorAll("[data-i18n]");
    for (var i = 0; i < nodes.length; i++) {
      var el = nodes[i],
        text = t(el.dataset.i18n, null, el);
      if (text === null) continue;
      el.innerHTML = text; // the dictionary is our own trusted text
    }
    var btns = document.querySelectorAll("[data-lang]");
    for (var j = 0; j < btns.length; j++) {
      btns[j].setAttribute(
        "aria-pressed",
        btns[j].dataset.lang === lang ? "true" : "false",
      );
    }
  }

  function setLang(l) {
    if (!I18N[l]) return;
    lang = l;
    store(l);
    try {
      var u = new URL(location.href);
      u.searchParams.set("lang", l);
      history.replaceState(null, "", u);
    } catch (e) {
      /* ignore */
    }
    render();
  }

  window.flasherI18n = { render: render, setLang: setLang, t: t };
  document.addEventListener("click", function (e) {
    var b = e.target.closest && e.target.closest("[data-lang]");
    if (b) setLang(b.dataset.lang);
  });
  if (document.readyState === "loading")
    document.addEventListener("DOMContentLoaded", render);
  else render();
})();
