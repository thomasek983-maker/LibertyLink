(() => {
  const languageButton = document.querySelector("[data-lang-toggle]");
  const menuButton = document.querySelector(".menu-toggle");
  const nav = document.querySelector(".site-nav");

  function setLanguage(language) {
    document.documentElement.lang = language;
    document.querySelectorAll("[data-en][data-cs]").forEach((element) => {
      const value = element.dataset[language];
      if (value !== undefined) element.textContent = value;
    });
    if (languageButton) {
      languageButton.textContent = language === "en" ? "CZ" : "EN";
      languageButton.setAttribute("aria-label", language === "en" ? "Switch to Czech" : "Switch to English");
    }
    try { localStorage.setItem("libertylink-language", language); } catch (_) {}
    document.dispatchEvent(new Event("libertylink-language"));
  }

  let savedLanguage = "en";
  try {
    const saved = localStorage.getItem("libertylink-language");
    if (saved === "en" || saved === "cs") savedLanguage = saved;
  } catch (_) {}
  setLanguage(savedLanguage);

  languageButton?.addEventListener("click", () => {
    setLanguage(document.documentElement.lang === "en" ? "cs" : "en");
  });

  menuButton?.addEventListener("click", () => {
    const expanded = menuButton.getAttribute("aria-expanded") === "true";
    menuButton.setAttribute("aria-expanded", String(!expanded));
    nav?.classList.toggle("nav-open", !expanded);
  });

  nav?.querySelectorAll("a").forEach((link) => {
    link.addEventListener("click", () => {
      nav.classList.remove("nav-open");
      menuButton?.setAttribute("aria-expanded", "false");
    });
  });

  document.querySelectorAll("[data-copy-target]").forEach((button) => {
    button.addEventListener("click", async () => {
      const target = document.getElementById(button.dataset.copyTarget);
      if (!target) return;
      const text = target.innerText;
      const language = document.documentElement.lang;
      const original = language === "cs" ? "Kopírovat" : "Copy";
      const copied = language === "cs" ? "Zkopírováno" : "Copied";
      try {
        if (navigator.clipboard?.writeText) {
          await navigator.clipboard.writeText(text);
        } else {
          const field = document.createElement("textarea");
          field.value = text;
          field.style.position = "fixed";
          field.style.opacity = "0";
          document.body.appendChild(field);
          field.select();
          document.execCommand("copy");
          field.remove();
        }
        button.textContent = copied;
        window.setTimeout(() => { button.textContent = original; }, 1400);
      } catch (_) {
        button.textContent = language === "cs" ? "Vyber příkaz" : "Select command";
      }
    });
  });
})();