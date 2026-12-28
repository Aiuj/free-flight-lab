// The chosen language, else the one of the browser.
const root = document.documentElement;
function show(language) {
  root.dataset.lang = root.lang = language;
  for (const button of document.querySelectorAll("[data-set]")) {
    button.setAttribute("aria-pressed", String(button.dataset.set === language));
  }
}
show(localStorage.getItem("language") || (navigator.language.startsWith("fr") ? "fr" : "en"));
for (const button of document.querySelectorAll("[data-set]")) {
  button.addEventListener("click", () => {
    localStorage.setItem("language", button.dataset.set);
    show(button.dataset.set);
  });
}
