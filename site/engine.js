/* The app's own digit pipeline, ported from C++ so this page can run it.

   Source of truth:
     app/src/main/cpp/digit_image.cpp   -> drawDigitImage()
     app/src/main/cpp/rasterize.h       -> rasterize()
     app/src/main/cpp/digit_network.cpp -> scoreDigit()

   The arithmetic is kept identical to the C++ on purpose: the same stroke
   geometry feeds the GPU shader, the CPU fallback and the network input, and
   tools/train_digits.py trains against this exact rasterizer. */

(function (root) {
  "use strict";

  var SIZE = 28;
  var INPUTS = SIZE * SIZE;
  var HIDDEN = 128;
  var OUTPUTS = 10;

  // Half the thickness of a stroke in a typical MNIST digit.
  var RADIUS = 1.2;
  var BOX = 20.0 - 2.0 * RADIUS;
  var MIDDLE = SIZE / 2.0;

  function clamp(value, low, high) {
    return value < low ? low : value > high ? high : value;
  }

  /* rasterize.h: one round-ended stroke, composited by the caller. */
  function rasterize(segment, radius, width, height, paint) {
    var x0 = segment.x0;
    var y0 = segment.y0;
    var x1 = segment.x1;
    var y1 = segment.y1;

    // static_cast<size_t>(clamp(position, 0, limit))
    function pixel(position, limit) {
      return Math.trunc(clamp(position, 0, limit));
    }

    var dx = x1 - x0;
    var dy = y1 - y0;
    var lengthSquared = dx * dx + dy * dy;

    var reach = radius + 1.0;
    var rowEnd = pixel(Math.max(y0, y1) + reach, height);
    var colBegin = pixel(Math.min(x0, x1) - reach, width);
    var colEnd = pixel(Math.max(x0, x1) + reach, width);

    for (var row = pixel(Math.min(y0, y1) - reach, height); row < rowEnd; row++) {
      for (var col = colBegin; col < colEnd; col++) {
        var px = col + 0.5 - x0;
        var py = row + 0.5 - y0;
        var along =
          lengthSquared > 0 ? clamp((px * dx + py * dy) / lengthSquared, 0, 1) : 0;
        var ox = px - along * dx;
        var oy = py - along * dy;
        var distance = Math.sqrt(ox * ox + oy * oy);
        var ink = clamp(radius + 0.5 - distance, 0, 1);
        if (ink > 0) paint(row, col, ink);
      }
    }
  }

  /* digit_image.cpp: scale to a 20x20 box, centre on the ink, draw into 28x28. */
  function drawDigitImage(segments) {
    var image = new Float32Array(INPUTS);
    if (!segments || segments.length === 0) return image;

    var left = Infinity;
    var top = Infinity;
    var right = -Infinity;
    var bottom = -Infinity;
    var weight = 0;
    var centerX = 0;
    var centerY = 0;

    for (var i = 0; i < segments.length; i++) {
      var s = segments[i];
      left = Math.min(left, s.x0, s.x1);
      right = Math.max(right, s.x0, s.x1);
      top = Math.min(top, s.y0, s.y1);
      bottom = Math.max(bottom, s.y0, s.y1);
      // The tiny extra weight keeps this defined for a single tap.
      var length = Math.hypot(s.x1 - s.x0, s.y1 - s.y0) + 1e-6;
      weight += length;
      centerX += (length * (s.x0 + s.x1)) / 2.0;
      centerY += (length * (s.y0 + s.y1)) / 2.0;
    }
    centerX /= weight;
    centerY /= weight;

    var extent = Math.max(right - left, bottom - top);
    var scale = extent > 0 ? BOX / extent : 1;

    for (var j = 0; j < segments.length; j++) {
      var t = segments[j];
      rasterize(
        {
          x0: (t.x0 - centerX) * scale + MIDDLE,
          y0: (t.y0 - centerY) * scale + MIDDLE,
          x1: (t.x1 - centerX) * scale + MIDDLE,
          y1: (t.y1 - centerY) * scale + MIDDLE
        },
        RADIUS,
        SIZE,
        SIZE,
        function (row, col, ink) {
          var index = row * SIZE + col;
          if (ink > image[index]) image[index] = ink;
        }
      );
    }
    return image;
  }

  /* digit_network.cpp: the Weights struct, in the order train_digits.py writes. */
  function parseWeights(buffer) {
    var all = new Float32Array(buffer);
    var expected = INPUTS * HIDDEN + HIDDEN + HIDDEN * OUTPUTS + OUTPUTS;
    if (all.length !== expected) {
      throw new Error("Expected " + expected + " weights, found " + all.length);
    }
    var a = INPUTS * HIDDEN;
    var b = a + HIDDEN;
    var c = b + HIDDEN * OUTPUTS;
    return {
      hidden: all.subarray(0, a),
      hiddenBias: all.subarray(a, b),
      output: all.subarray(b, c),
      outputBias: all.subarray(c, c + OUTPUTS)
    };
  }

  /* digit_network.cpp: two single-row matrix products, ReLU between them. */
  function scoreDigit(image, weights) {
    var hidden = new Float32Array(HIDDEN);
    for (var k = 0; k < HIDDEN; k++) {
      var sum = 0;
      for (var i = 0; i < INPUTS; i++) sum += image[i] * weights.hidden[i * HIDDEN + k];
      hidden[k] = Math.max(sum + weights.hiddenBias[k], 0);
    }

    var scores = new Float32Array(OUTPUTS);
    for (var j = 0; j < OUTPUTS; j++) {
      var total = 0;
      for (var m = 0; m < HIDDEN; m++) total += hidden[m] * weights.output[m * OUTPUTS + j];
      scores[j] = total + weights.outputBias[j];
    }
    return scores;
  }

  function argmax(scores) {
    var best = 0;
    for (var i = 1; i < scores.length; i++) if (scores[i] > scores[best]) best = i;
    return best;
  }

  /* Sample strokes for visitors who would rather not draw. Coordinates are in
     a 280x280 box, like the canvas the old site used. */
  function preset(digit, steps) {
    var count = steps || 44;
    var points = [];
    for (var i = 0; i <= count; i++) {
      var t = i / count;
      if (digit === 3) {
        if (t < 0.5) {
          var a = -Math.PI * 0.78 + t * 2 * Math.PI * 1.28;
          points.push({ x: 140 + Math.cos(a) * 52, y: 100 + Math.sin(a) * 42 });
        } else {
          var a2 = -Math.PI * 0.5 + (t - 0.5) * 2 * Math.PI * 1.32;
          points.push({ x: 140 + Math.cos(a2) * 58, y: 184 + Math.sin(a2) * 48 });
        }
      } else if (digit === 8) {
        var b = t * Math.PI * 2;
        points.push({ x: 140 + Math.sin(b * 2) * 56, y: 140 - Math.cos(b) * 86 });
      } else {
        if (t < 0.28) {
          var u = t / 0.28;
          points.push({ x: 192 - u * 96, y: 64 });
        } else if (t < 0.52) {
          var u2 = (t - 0.28) / 0.24;
          points.push({ x: 96, y: 64 + u2 * 66 });
        } else {
          var u3 = (t - 0.52) / 0.48;
          var c = -Math.PI * 0.65 + u3 * Math.PI * 1.45;
          points.push({ x: 142 + Math.cos(c) * 56, y: 174 + Math.sin(c) * 52 });
        }
      }
    }
    var segments = [];
    for (var k = 1; k < points.length; k++) {
      segments.push({
        x0: points[k - 1].x,
        y0: points[k - 1].y,
        x1: points[k].x,
        y1: points[k].y
      });
    }
    return { points: points, segments: segments };
  }

  root.DigitEngine = {
    SIZE: SIZE,
    INPUTS: INPUTS,
    HIDDEN: HIDDEN,
    OUTPUTS: OUTPUTS,
    RADIUS: RADIUS,
    BOX: BOX,
    rasterize: rasterize,
    drawDigitImage: drawDigitImage,
    parseWeights: parseWeights,
    scoreDigit: scoreDigit,
    argmax: argmax,
    preset: preset
  };
})(typeof globalThis !== "undefined" ? globalThis : this);
