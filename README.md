# Website

The presentation page of the game, in French and English. Plain HTML, CSS and one script: no build step. Open `index.html` in a browser.

- Every text is written in both languages, side by side. No accent rule applies here: that one is for the texts inside the game.
- Never present a site, the air or the wing as reliable for real flying. Keep the warning, and mark simulated values as *estimate*.
- Images are screenshots of the game, as JPEG or PNG outside Git LFS: GitHub Pages does not serve LFS files.
- The download button points to the release page. Change the version in `index.html` with each release.

## Publishing (owner approval needed)

GitHub Pages serves a branch, from its root. After the merge into `main`:

```powershell
git subtree push --prefix website origin gh-pages
```

Then, on GitHub, **Settings → Pages**: deploy from the branch `gh-pages`, folder `/`. The address is `https://aiuj.github.io/free-flight-lab/`. Run the same command after each change.
