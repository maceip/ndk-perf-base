/* The three interactive instruments on the page: the ink pad, the matmul
   dispatcher and the rename preview. Each one computes the real rule from the
   source rather than a model of it. */

(function () {
  "use strict";

  var E = window.DigitEngine;

  /* ------------------------------------------------------------------ */
  /* The ink pad                                                         */
  /* ------------------------------------------------------------------ */

  var pad = document.getElementById("pad");
  var tensorCanvas = document.getElementById("tensor");
  var readout = document.getElementById("readout");
  var scoresEl = document.getElementById("scores");
  var statusEl = document.getElementById("pad-status");
  var weightsStatus = document.getElementById("weights-status");
  var clearButton = document.getElementById("clear");

  var CANVAS = 280;
  var segments = [];
  var weights = null;
  var drawing = false;
  var lastPoint = null;

  function buildScoreRows() {
    if (!scoresEl) return;
    for (var digit = 0; digit < 10; digit++) {
      var row = document.createElement("li");
      row.className = "scores__row";
      row.innerHTML =
        '<span class="scores__digit">' +
        digit +
        '</span><span class="scores__track"><span class="scores__bar"></span></span>' +
        '<span class="scores__value"></span>';
      scoresEl.appendChild(row);
    }
  }

  function drawPad() {
    if (!pad) return;
    var dpr = window.devicePixelRatio || 1;
    if (pad.width !== CANVAS * dpr) {
      pad.width = CANVAS * dpr;
      pad.height = CANVAS * dpr;
    }
    var ctx = pad.getContext("2d");
    ctx.save();
    ctx.scale(dpr, dpr);
    ctx.clearRect(0, 0, CANVAS, CANVAS);

    // The same centre cross DrawingView draws.
    ctx.strokeStyle = "rgba(237, 229, 213, 0.16)";
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(CANVAS / 2, 12);
    ctx.lineTo(CANVAS / 2, CANVAS - 12);
    ctx.moveTo(12, CANVAS / 2);
    ctx.lineTo(CANVAS - 12, CANVAS / 2);
    ctx.stroke();

    ctx.strokeStyle = "#ede5d5";
    ctx.lineWidth = 14;
    ctx.lineCap = "round";
    ctx.lineJoin = "round";
    for (var i = 0; i < segments.length; i++) {
      var s = segments[i];
      ctx.beginPath();
      ctx.moveTo(s.x0, s.y0);
      ctx.lineTo(s.x1, s.y1);
      ctx.stroke();
    }
    ctx.restore();
  }

  function drawTensor(image) {
    if (!tensorCanvas) return;
    var ctx = tensorCanvas.getContext("2d");
    var frame = ctx.createImageData(E.SIZE, E.SIZE);
    for (var i = 0; i < image.length; i++) {
      frame.data[i * 4] = 237;
      frame.data[i * 4 + 1] = 229;
      frame.data[i * 4 + 2] = 213;
      frame.data[i * 4 + 3] = Math.round(image[i] * 255);
    }
    ctx.putImageData(frame, 0, 0);
  }

  function setScores(scores, best) {
    if (!scoresEl) return;
    var rows = scoresEl.children;
    if (!scores) {
      for (var i = 0; i < rows.length; i++) {
        rows[i].classList.remove("is-best");
        rows[i].querySelector(".scores__bar").style.width = "0%";
        rows[i].querySelector(".scores__value").textContent = "";
      }
      return;
    }
    var low = Infinity;
    var high = -Infinity;
    for (var j = 0; j < scores.length; j++) {
      if (scores[j] < low) low = scores[j];
      if (scores[j] > high) high = scores[j];
    }
    var span = high - low || 1;
    for (var k = 0; k < rows.length; k++) {
      var row = rows[k];
      row.classList.toggle("is-best", k === best);
      row.querySelector(".scores__bar").style.width =
        (((scores[k] - low) / span) * 100).toFixed(1) + "%";
      row.querySelector(".scores__value").textContent = scores[k].toFixed(2);
    }
  }

  function update() {
    drawPad();
    if (!E) return;

    var image = E.drawDigitImage(segments);
    drawTensor(image);

    if (segments.length === 0) {
      readout.textContent = "—";
      setScores(null, -1);
      statusEl.textContent = "Draw a digit, or press a sample.";
      return;
    }

    if (!weights) {
      readout.textContent = "—";
      statusEl.textContent = "Waiting for the weights.";
      return;
    }

    var ink = 0;
    for (var i = 0; i < image.length; i++) if (image[i] > 0.15) ink++;

    var scores = E.scoreDigit(image, weights);
    var best = E.argmax(scores);

    if (ink < 12) {
      readout.textContent = "?";
      setScores(scores, -1);
      statusEl.textContent = "Not enough ink yet — keep drawing.";
      return;
    }

    readout.textContent = String(best);
    setScores(scores, best);
    statusEl.textContent = segments.length + " segments, " + ink + " inked pixels.";
  }

  function pointFromEvent(event) {
    var rect = pad.getBoundingClientRect();
    return {
      x: ((event.clientX - rect.left) / rect.width) * CANVAS,
      y: ((event.clientY - rect.top) / rect.height) * CANVAS
    };
  }

  if (pad) {
    pad.addEventListener("pointerdown", function (event) {
      pad.setPointerCapture(event.pointerId);
      drawing = true;
      lastPoint = pointFromEvent(event);
      // A tap is a segment whose ends are the same.
      segments.push({
        x0: lastPoint.x,
        y0: lastPoint.y,
        x1: lastPoint.x + 0.1,
        y1: lastPoint.y + 0.1
      });
      update();
    });

    pad.addEventListener("pointermove", function (event) {
      if (!drawing) return;
      var list =
        typeof event.getCoalescedEvents === "function" ? event.getCoalescedEvents() : null;
      if (!list || list.length === 0) list = [event];
      for (var i = 0; i < list.length; i++) {
        var point = pointFromEvent(list[i]);
        segments.push({ x0: lastPoint.x, y0: lastPoint.y, x1: point.x, y1: point.y });
        lastPoint = point;
      }
      update();
    });

    var end = function () {
      drawing = false;
      lastPoint = null;
    };
    pad.addEventListener("pointerup", end);
    pad.addEventListener("pointercancel", end);
  }

  var presets = document.querySelectorAll("[data-preset]");
  for (var p = 0; p < presets.length; p++) {
    presets[p].addEventListener("click", function (event) {
      var digit = parseInt(event.currentTarget.getAttribute("data-preset"), 10);
      segments = E.preset(digit, 44).segments.slice();
      update();
    });
  }

  if (clearButton) {
    clearButton.addEventListener("click", function () {
      segments = [];
      update();
    });
  }

  buildScoreRows();
  update();

  if (E && weightsStatus) {
    fetch("./digits.bin")
      .then(function (response) {
        if (!response.ok) throw new Error("HTTP " + response.status);
        return response.arrayBuffer();
      })
      .then(function (buffer) {
        weights = E.parseWeights(buffer);
        weightsStatus.textContent = "Weights loaded: 101,770 floats from digits.bin.";
        update();
      })
      .catch(function () {
        weightsStatus.textContent =
          "The weights could not be loaded, so nothing can be scored here.";
      });
  }

  /* ------------------------------------------------------------------ */
  /* The dispatcher — matmul.cpp's real condition                         */
  /* ------------------------------------------------------------------ */

  var rowsInput = document.getElementById("rows");
  var innerInput = document.getElementById("inner");
  var colsInput = document.getElementById("cols");
  var sme2Input = document.getElementById("sme2");
  var kernelEl = document.getElementById("verdict-kernel");
  var whyEl = document.getElementById("verdict-why");

  function positive(input) {
    var value = parseInt(input.value, 10);
    return value > 0 ? value : 1;
  }

  function judge() {
    if (!rowsInput) return;
    var m = positive(rowsInput);
    var k = positive(innerInput);
    var n = positive(colsInput);
    var work = m * k * n;
    var kernel;
    var why;

    if (!sme2Input.checked) {
      kernel = "NEON";
      why =
        "This CPU does not report SME2, so the NEON kernel runs. On other architectures the " +
        "portable C++ kernel is used instead.";
    } else if (m < 5) {
      kernel = "NEON";
      why =
        "Only " +
        m +
        (m === 1 ? " row" : " rows") +
        ". SME2 costs as much for one row as for a whole vector, so up to four rows stay on NEON.";
    } else if (work < 1000) {
      kernel = "NEON";
      why =
        work.toLocaleString() +
        " multiply-adds is under the 1,000 threshold, so the SME2 start-up cost outweighs the work.";
    } else {
      kernel = "SME2";
      why =
        m +
        " rows and " +
        work.toLocaleString() +
        " multiply-adds clear both gates, so the ZA-tile outer products run.";
    }

    kernelEl.textContent = kernel;
    whyEl.textContent = why;
  }

  var dispatcherInputs = [rowsInput, innerInput, colsInput, sme2Input];
  for (var d = 0; d < dispatcherInputs.length; d++) {
    if (dispatcherInputs[d]) {
      dispatcherInputs[d].addEventListener("input", judge);
      dispatcherInputs[d].addEventListener("change", judge);
    }
  }

  var shapes = document.querySelectorAll("[data-shape]");
  for (var s2 = 0; s2 < shapes.length; s2++) {
    shapes[s2].addEventListener("click", function (event) {
      var parts = event.currentTarget.getAttribute("data-shape").split(",");
      rowsInput.value = parts[0];
      innerInput.value = parts[1];
      colsInput.value = parts[2];
      judge();
    });
  }

  judge();

  /* ------------------------------------------------------------------ */
  /* The rename preview — tools/rename_project.py's real rules           */
  /* ------------------------------------------------------------------ */

  var RESERVED = {};
  "abstract as assert boolean break byte case catch char class const continue default do double else enum extends false final finally float for fun goto if implements import in instanceof int interface is long native new null object package private protected public return short static strictfp super switch synchronized this throw throws transient true try typeof val var void volatile when while"
    .split(" ")
    .forEach(function (word) {
      if (word) RESERVED[word] = true;
    });

  var NAME_PATTERN = /^[A-Za-z0-9][A-Za-z0-9 _.-]*$/;
  var PART_PATTERN = /^[a-z][a-z0-9_]*$/;

  var OLD_NAME = "NDK App Template";
  var OLD_PACKAGE = "com.example.myapplication";

  var nameInput = document.getElementById("app-name");
  var packageInput = document.getElementById("app-package");
  var errorEl = document.getElementById("renamer-error");
  var rewritesEl = document.getElementById("rewrites");
  var commandEl = document.getElementById("start-command");

  function validate(name, pkg) {
    if (!NAME_PATTERN.test(name) || name !== name.trim()) {
      return "Use a name starting with a letter or digit, containing letters, digits, spaces, _, . or -";
    }
    var parts = pkg.split(".");
    for (var i = 0; i < parts.length; i++) {
      if (!PART_PATTERN.test(parts[i]) || RESERVED[parts[i]]) {
        return "Use a lowercase reverse-domain package without Java or Kotlin keywords";
      }
    }
    if (parts.length < 2) {
      return "Use a lowercase reverse-domain package without Java or Kotlin keywords";
    }
    return "";
  }

  function row(file, from, to) {
    var item = document.createElement("li");
    item.className = "rewrite";
    item.innerHTML =
      '<span class="rewrite__file"></span><span class="rewrite__change">' +
      '<span class="rewrite__from"></span> <span class="rewrite__arrow">→</span> ' +
      '<span class="rewrite__to"></span></span>';
    item.querySelector(".rewrite__file").textContent = file;
    item.querySelector(".rewrite__from").textContent = from;
    item.querySelector(".rewrite__to").textContent = to;
    return item;
  }

  function renderRenamer() {
    if (!nameInput) return;
    var name = nameInput.value;
    var pkg = packageInput.value;
    var problem = validate(name, pkg);

    errorEl.textContent = problem;
    rewritesEl.innerHTML = "";

    if (problem) return;

    var oldPath = OLD_PACKAGE.replace(/./g, "/");
    var newPath = pkg.replace(/./g, "/");

    rewritesEl.appendChild(
      row("settings.gradle.kts", 'rootProject.name = "' + OLD_NAME + '"', 'rootProject.name = "' + name + '"')
    );
    rewritesEl.appendChild(
      row("app/src/main/cpp/CMakeLists.txt", 'project("' + OLD_NAME + '"', 'project("' + name + '"')
    );
    rewritesEl.appendChild(
      row("app/src/main/res/values/strings.xml", "app_name → " + OLD_NAME, "app_name → " + name)
    );
    rewritesEl.appendChild(
      row("app/build.gradle.kts", '"' + OLD_PACKAGE + '"', '"' + pkg + '"')
    );
    rewritesEl.appendChild(
      row("app/src/main/cpp/app.cpp", oldPath + "/DigitCanvas", newPath + "/DigitCanvas")
    );
    rewritesEl.appendChild(
      row("app/src/main/res/layout/activity_main.xml", OLD_PACKAGE + ".DrawingView", pkg + ".DrawingView")
    );
    rewritesEl.appendChild(
      row("app/src/{main,test,androidTest}/java", oldPath + "/", newPath + "/")
    );

    if (commandEl) {
      commandEl.textContent =
        'python3 tools/rename_project.py --name "' +
        name +
        '" --package ' +
        pkg +
        " --dry-run\n" +
        'python3 tools/rename_project.py --name "' +
        name +
        '" --package ' +
        pkg +
        "\n" +
        "./gradlew :app:assembleDebug";
    }
  }

  if (nameInput && packageInput) {
    nameInput.addEventListener("input", renderRenamer);
    packageInput.addEventListener("input", renderRenamer);
    renderRenamer();
  }
})();
