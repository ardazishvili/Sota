# Sota roadmap

Open `roadmap/index.html` in a browser to view the checked-in snapshot. Refresh
it from GitHub with `python3 roadmap/generate.py roadmap/index.html`.

To publish the live roadmap, select **GitHub Actions** under **Settings → Pages →
Build and deployment → Source**. Then run **Publish roadmap** from the Actions
tab on `main`. The deployment links to the published roadmap. The workflow
refreshes it when an issue closes, reopens, or changes milestone, and when a
milestone changes.
