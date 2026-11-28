#include "app/SymbolSets.h"

#include <QCoreApplication>

namespace {

// Space-separated, because one symbol can be several code points (pairs, variation selectors, joiners).
QStringList split(const char16_t *symbols)
{
    return QString::fromUtf16(symbols).split(u' ', Qt::SkipEmptyParts);
}

} // namespace

std::vector<SymbolSet> symbolSets()
{
    return {
        {QCoreApplication::translate("SymbolSets", "Arrows"), split(u"← ↑ → ↓ ⇐ ⇑ ⇒ ⇓ ⇔ ⇕ ↺ ↻ ↦ ↳ ⇄ ⇆ ➜ ➔ ➤ ▲ ▼")},
        {QCoreApplication::translate("SymbolSets", "Math"), split(u"± × ÷ ∓ ≠ ≈ ≡ ≤ ≥ ≪ ≫ ∞ ∝ √ ∛ ∑ ∏ ∫ ∂ ∇ ∆ ∈ ∉ ∋ ⊂ ⊃ ⊆ ⊇ ∪ ∩ ∅ ∀ ∃ ∄ ¬ ∧ ∨ ⊕ ⊗ ∴ ∵ ° ′ ″ ‰ ½ ⅓ ¼ ¾ ² ³")},
        {QCoreApplication::translate("SymbolSets", "Typography"), split(u"– — … • · ‣ « » ‹ › „ ” “ ‘ ’ ¡ ¿ § ¶ † ‡ © ® ™ ℠ № ⁂ ※ ‖ ¦")},
        {QCoreApplication::translate("SymbolSets", "Currency"), split(u"€ £ ¥ ¢ $ ₽ ₹ ₩ ₪ ₫ ₴ ₺ ₿ ₦ ฿ ﷼ zł")},
        {QCoreApplication::translate("SymbolSets", "Greek"), split(u"α β γ δ ε ζ η θ ι κ λ μ ν ξ ο π ρ σ ς τ υ φ χ ψ ω Α Β Γ Δ Ε Ζ Η Θ Ι Κ Λ Μ Ν Ξ Ο Π Ρ Σ Τ Υ Φ Χ Ψ Ω")},
        {QCoreApplication::translate("SymbolSets", "Marks"), split(u"✓ ✔ ✗ ✘ ☐ ☑ ☒ ★ ☆ ♥ ♡ ♦ ♣ ♠ ● ○ ◆ ◇ ■ □ ▪ ▫ ♪ ♫ ☀ ☁ ☂ ☎ ✉ ✎ ✂ ⚑ ⚐ ⚠ ⚡ ⌘ ⌥ ⇧ ⏎ ⌫ ␣")},
        {QCoreApplication::translate("SymbolSets", "Emoji"), split(
            u"😀 😃 😄 😁 😆 😅 😂 🤣 🙂 😉 😊 😇 😍 🥰 😘 😋 😜 🤔 🤨 😐 😑 😶 🙄 😏 😴 😎 🤓 🥳 😕 😟 😮 😲 😳 🥺 😢 😭 😱 😡 🤯 🥶 🤒 🤝 "
            u"👍 👎 👌 ✌️ 🤞 👏 🙌 🙏 💪 👀 👋 ✋ 👉 👈 👆 👇 🧠 👤 👥 👩‍💻 👨‍💻 "
            u"✅ ❌ ❎ ⭐ 🌟 ✨ 🔥 💡 🎉 🎯 🏆 🥇 🚀 💥 ⚡ ⚠️ 🚧 🛑 ❗ ❓ ❤️ 💔 💯 "
            u"📌 📍 📎 📝 📄 📁 📂 📅 📆 📊 📈 📉 📋 📚 📖 🔖 🏷️ 🔗 🔍 🔎 🔒 🔓 🔑 🔔 💬 💭 📧 📞 📷 🎥 🎵 🖥️ 💻 📱 ⌨️ 🖨️ 💾 🗑️ 🛠️ 🔧 🔨 ⚙️ 🧪 🐛 🤖 "
            u"⏰ ⏳ ⌛ 🕐 🌍 🌈 ☀️ 🌙 ☁️ 🌧️ ❄️ 🌱 🌳 🍀 🌸 ☕ 🍕 🍺 🐱 🐶 🏠 🏢 🚗 ✈️ 🚲 💰 💳 🎁 🇵🇱")},
    };
}
