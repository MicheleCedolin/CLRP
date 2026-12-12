/* Guide page: chapter buttons seek the video. */
(function () {
  var v = document.getElementById('guide-video');
  if (!v) return;
  document.querySelectorAll('.guide-chapters button[data-t]').forEach(function (b) {
    b.addEventListener('click', function () {
      v.currentTime = Number(b.getAttribute('data-t')) || 0;
      var p = v.play(); if (p && p.catch) p.catch(function () {});
      if (window.famCount) window.famCount('guide-chapter');
    });
  });
  var counted = false;
  v.addEventListener('play', function () { if (!counted && window.famCount) { counted = true; window.famCount('guide-play'); } });
})();
