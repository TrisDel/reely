// Expo reads this instead of app.json alone: app.json, plus app.local.json
// if it's there. That file holds what EAS adds for your own account (the
// project id under extra.eas, your owner name) and is never committed, so
// `git pull` never trips over it. .easignore still sends it to EAS builds.
const fs = require("fs")
const path = require("path")

module.exports = ({ config }) => {
  const file = path.join(__dirname, "app.local.json")
  if (!fs.existsSync(file)) return config
  const local = JSON.parse(fs.readFileSync(file, "utf8"))
  const mine = local.expo || local
  return {
    ...config,
    ...mine,
    extra: { ...config.extra, ...mine.extra, eas: { ...config.extra?.eas, ...mine.extra?.eas } },
  }
}
