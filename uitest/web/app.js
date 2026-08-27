"use strict";

const fixture = Object.freeze({
  decks: [
    { key: "biology", title: "Cell biology", profiles: ["Structure → function"] },
    { key: "languages", title: "Languages", profiles: ["Romaji → Spanish", "Spanish → Japanese + Greek"] }
  ],
  card: {
    inputs: [{ label: "Structure", text: "Plasma membrane" }],
    outputs: [
      { label: "Location", text: "Cell boundary surrounding the cytoplasm." },
      { label: "Function", text: "Controls exchange and maintains a distinct internal environment." },
      { label: "Mechanism", text: "The bilayer is a selective barrier regulated by proteins and gradients." }
    ]
  }
});

const screen = document.querySelector("#screen");
const actions = document.querySelector("#actions");
const back = document.querySelector("#back");
const title = document.querySelector("#title");
let state = { view: "decks", deck: null, profile: null, revealed: false, count: 20, shuffle: true };

function button(label, action, className = "") {
  return `<button data-action="${action}" class="${className}">${label}</button>`;
}

function render() {
  back.hidden = state.view === "decks";
  actions.innerHTML = "";
  if (state.view === "decks") {
    title.textContent = "KOBICARDS";
    screen.innerHTML = `<p class="eyebrow">DECKS</p>${fixture.decks.map((deck, index) =>
      `<button class="row" data-action="deck" data-index="${index}">${deck.title}</button>`).join("")}`;
  } else if (state.view === "profiles") {
    title.textContent = "STUDY PROFILES";
    screen.innerHTML = fixture.decks[state.deck].profiles.map((profile, index) =>
      `<button class="row" data-action="profile" data-index="${index}">${profile}</button>`).join("");
  } else if (state.view === "setup") {
    title.textContent = "REVIEW SETUP";
    screen.innerHTML = `<p class="eyebrow">CARDS</p><div class="choice">
      ${[10, 20, 30].map(n => `<button data-action="count" data-value="${n}" aria-pressed="${state.count === n}">${n}</button>`).join("")}
      </div><p class="eyebrow">ORDER</p><div class="choice">
      <button data-action="shuffle" aria-pressed="${state.shuffle}">SHUFFLE</button>
      <button data-action="ordered" aria-pressed="${!state.shuffle}">ORDERED</button></div>`;
    actions.innerHTML = button("START", "start");
  } else {
    title.textContent = state.revealed ? "CHECK" : "QUESTION";
    const cells = [...fixture.card.inputs, ...(state.revealed ? fixture.card.outputs : [])];
    screen.innerHTML = cells.map(cell => `<article class="cell"><small>${cell.label}</small><span>${cell.text}</span></article>`).join("");
    actions.innerHTML = state.revealed
      ? button("NO", "rate", "no") + button("EFFORT", "rate", "effort") + button("YES", "rate", "yes")
      : button("REVEAL", "reveal");
  }
}

document.addEventListener("click", event => {
  const target = event.target.closest("[data-action]");
  if (!target) return;
  const action = target.dataset.action;
  if (action === "deck") { state.deck = Number(target.dataset.index); state.view = "profiles"; }
  else if (action === "profile") { state.profile = Number(target.dataset.index); state.view = "setup"; }
  else if (action === "count") state.count = Number(target.dataset.value);
  else if (action === "shuffle" || action === "ordered") state.shuffle = action === "shuffle";
  else if (action === "start") { state.view = "review"; state.revealed = false; }
  else if (action === "reveal") state.revealed = true;
  else if (action === "rate") state.revealed = false;
  render();
});

back.addEventListener("click", () => {
  if (state.view === "review" && state.revealed) state.revealed = false;
  else if (state.view === "review") state.view = "setup";
  else if (state.view === "setup") state.view = "profiles";
  else state.view = "decks";
  render();
});

render();
