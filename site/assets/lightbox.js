// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster
// Enlarges a screenshot (figure.shot > img) in an overlay when it is clicked or opened with Enter or Space.
// The overlay closes with Esc, with a click anywhere (outside the picture, on it or on the close button), and
// gives the focus back to the picture. Without this script the pictures are plain images.
(function () {
  "use strict";
  var pictures = document.querySelectorAll("figure.shot > img");
  if (!pictures.length) return;

  var closeLabel = document.documentElement.lang === "ja" ? "閉じる" : "Close";
  var openLabel = document.documentElement.lang === "ja" ? "拡大して表示" : "Enlarge";

  var overlay = document.createElement("div");
  overlay.className = "lightbox";
  overlay.hidden = true;
  overlay.setAttribute("role", "dialog");
  overlay.setAttribute("aria-modal", "true");
  var big = document.createElement("img");
  big.className = "lightbox-image";
  var closeButton = document.createElement("button");
  closeButton.type = "button";
  closeButton.className = "lightbox-close";
  closeButton.textContent = "×";
  closeButton.setAttribute("aria-label", closeLabel);
  overlay.appendChild(big);
  overlay.appendChild(closeButton);
  document.body.appendChild(overlay);

  var opener = null;

  function open(picture) {
    opener = picture;
    big.src = picture.currentSrc || picture.src;
    big.alt = picture.alt;
    overlay.setAttribute("aria-label", picture.alt);
    overlay.hidden = false;
    document.documentElement.classList.add("lightbox-open");
    closeButton.focus();
  }

  function close() {
    if (overlay.hidden) return;
    overlay.hidden = true;
    big.removeAttribute("src");
    document.documentElement.classList.remove("lightbox-open");
    if (opener) opener.focus();
    opener = null;
  }

  Array.prototype.forEach.call(pictures, function (picture) {
    picture.classList.add("zoomable");
    picture.tabIndex = 0;
    picture.setAttribute("role", "button");
    picture.setAttribute("aria-label", openLabel + ": " + picture.alt);
    picture.addEventListener("click", function () {
      open(picture);
    });
    picture.addEventListener("keydown", function (event) {
      if (event.key === "Enter") {
        event.preventDefault();
        open(picture);
      } else if (event.key === " ") {
        event.preventDefault(); // opens on keyup, so that the keyup does not click the close button
      }
    });
    picture.addEventListener("keyup", function (event) {
      if (event.key === " ") {
        event.preventDefault();
        open(picture);
      }
    });
  });

  overlay.addEventListener("click", close);
  document.addEventListener("keydown", function (event) {
    if (overlay.hidden) return;
    if (event.key === "Escape") {
      event.preventDefault();
      close();
    } else if (event.key === "Tab") {
      event.preventDefault(); // the close button is the only control: keep the focus inside the overlay
      closeButton.focus();
    }
  });
})();
