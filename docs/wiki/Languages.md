# Languages

*Simple at the top, making your own below.*

F.A.P.S's windows come in **English**, **Deutsch**, **Français** and **简体中文**. You don't have to do anything: it
follows the game.

## Which language you get

Unless you choose one, F.A.P.S goes by the first of these that says anything:

1. the language of the game's text (the one you set in the game's own options, not the one of its voices);
2. the language Steam has for the game;
3. the language of Windows.

If F.A.P.S has no table for that language, it's English; it doesn't go on to the next one. Traditional Chinese gets the
simplified table for now.

To choose for yourself, click the small button with the flag in F.A.P.S's first window, beside **Controls**. The languages
open below it, and close again as soon as you click one. It changes at once, no restart, and stays that way over updates;
**Automatic**, the first in the list, goes back to following the game. **Settings** has the same list in its first line,
**Language**. The word "Language" is always there in English beside your own, so you can find your way back if somebody
has been playing with it.

Pack names, stage names and character names stay as their authors (or the game) wrote them. So does `FAPS.log`: it's
always in English, so whoever helps you can read it.

## These are not from a native speaker

The German, French and Chinese were made by machine and read through, but not by someone who grew up with the language. If
a line reads oddly, it probably is. You can put it right yourself, and if you send it to me I'll put it into F.A.P.S for
everyone.

## Correct a line, or add a language

You need a text editor, or [Poedit](https://poedit.net), which is made for this sort of file.

1. Set **Language** to the one you want to correct. For a new language, set it to English.
2. **Settings > Advanced > Translating F.A.P.S > Write the strings to a file**. The line under it says where the file is:
   `bin64\FAPS\Languages\To translate`, named after the language (`new.po` for a new one).
3. Put your words after `msgstr`. The English above it (`msgid`) stays as it is.

   ```po
   msgid "Import animation"
   msgstr "Importar animación"
   ```

4. For a new language, fill in the lines at the top: `Language` (its code, `es`), `X-Language-Name` (what it calls itself,
   `Español`) and `Plural-Forms` (Poedit knows it).
5. Save it as UTF-8 in `bin64\FAPS\Languages`, one folder up, under the language's code: `es.po`, `pt-BR.po`, `de.po`.
6. **Read the files again**. A new language now stands in the list; a correction shows at once.

What your file leaves out comes from F.A.P.S's own table if it has one for that language, or shows in English. So a file with
the one line you didn't like is all you need, and it survives updates.

**Leave as they are:** anything in curly brackets (`{file}`, `{n}`), anything that starts with `%` (`%s`, `%.2f`), and line
breaks written `\n`. They're where F.A.P.S puts a name or a number. A line where one of them went missing isn't used, and
Settings tells you which line and why. One bad line never costs you the rest.

F.A.P.S writes with the fonts Windows has: Latin, Greek and Cyrillic letters, Chinese, Japanese and Korean. Other scripts,
such as Thai or Hindi, can't be drawn yet. If there are no letters here for the language chosen, the windows stay in English
and say so, and your choice is kept.
