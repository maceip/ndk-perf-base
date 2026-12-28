/* Progressive enhancement for the Split Frame system.
   Everything on the page is readable with this file absent: the rails only
   add motion, they never hide content. */

(function () {
  var root = document.documentElement;
  root.classList.add("js");

  var reduce = window.matchMedia("(prefers-reduced-motion: reduce)");

  function stagger(nodes, step) {
    for (var i = 0; i < nodes.length; i++) {
      nodes[i].style.setProperty("--delay", i * step + "ms");
    }
  }

  function openAperture() {
    var aperture = document.querySelector(".aperture");
    if (!aperture) return;
    stagger(aperture.querySelectorAll(".aperture__word span"), 90);
    requestAnimationFrame(function () {
      requestAnimationFrame(function () {
        aperture.classList.add("is-open");
      });
    });
  }

  function rails() {
    var nodes = document.querySelectorAll("[data-rail]");
    if (!nodes.length) return;

    if (reduce.matches || !("IntersectionObserver" in window)) {
      for (var i = 0; i < nodes.length; i++) nodes[i].classList.add("is-in");
      return;
    }

    var observer = new IntersectionObserver(
      function (entries) {
        for (var i = 0; i < entries.length; i++) {
          if (entries[i].isIntersecting) {
            entries[i].target.classList.add("is-in");
            observer.unobserve(entries[i].target);
          }
        }
      },
      { rootMargin: "0px 0px -12% 0px", threshold: 0.08 }
    );

    for (var j = 0; j < nodes.length; j++) observer.observe(nodes[j]);
  }

  function copyButtons() {
    var buttons = document.querySelectorAll("[data-copy]");
    for (var i = 0; i < buttons.length; i++) {
      buttons[i].addEventListener("click", function (event) {
        var button = event.currentTarget;
        var target = document.getElementById(button.getAttribute("data-copy"));
        if (!target || !navigator.clipboard) return;
        navigator.clipboard.writeText(target.textContent.trim()).then(function () {
          var previous = button.textContent;
          button.textContent = "Copied";
          setTimeout(function () {
            button.textContent = previous;
          }, 1600);
        });
      });
    }
  }

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", function () {
      openAperture();
      rails();
      copyButtons();
    });
  } else {
    openAperture();
    rails();
    copyButtons();
  }
})();
