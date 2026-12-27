const frames = [
  [
    "b1230",
    "Uptown",
    "Mega Man runs past a green storefront and trees in Uptown"
  ],
  [
    "b0990",
    "City Hall",
    "Mega Man approaches City Hall under a bright blue sky"
  ],
  [
    "c0870",
    "Apple Market",
    "A cat greets Mega Man in Apple Market"
  ],
  [
    "f1230",
    "Downtown",
    "Mega Man faces a truck on a Downtown street"
  ],
  [
    "0750",
    "Tutorial Ruins",
    "Mega Man runs through the stone passage"
  ],
  [
    "0260",
    "Title screen",
    "Mega Man Legends title screen with two Servbots"
  ]
];
let current = 0;
function showFrame(delta) {
  current = (current + delta + frames.length) % frames.length;
  const [id,title,alt] = frames[current];
  const shot = document.getElementById('shot');
  shot.src = globalThis.localFrames?.[id] || 'frame_' + id + '.png';
  shot.alt = alt;
  document.getElementById('scene').textContent = title;
  document.getElementById('count').textContent = String(current + 1).padStart(2,'0');
}
document.getElementById('prev').onclick = () => showFrame(-1);
document.getElementById('next').onclick = () => showFrame(1);
