# Translation glossary

The words Lilivy uses for the terms of jewelry and CAD, one per term in each
language, so that a menu, a message and a tooltip call a thing by the same
name. A translation follows it; a word that turns out wrong is changed here
and in `src/ui/translations/` together (ADR031). How to add or change a text
is in [CONTRIBUTING.md](../CONTRIBUTING.md) §Adding or translating a text.

## Style

- **Spanish** is neutral: no *tú*, *vos* or *vosotros*. A message that asks
  for something uses *usted* without the word ("Escriba un comando"); a
  button or a menu is an infinitive or a noun ("Guardar", "Extrusión").
- **French** says *vous* ("Tapez une commande"), and a button or a menu is an
  infinitive or a noun. A no-break space (U+00A0) goes before `:`, `;`, `?`,
  `!` and `%`, and inside « ».
- **Portuguese (Brazil)** asks as *você* does, without the word ("Digite um
  comando"); a button or a menu is an infinitive or a noun.
- **Portuguese (Portugal)** has its own words ("Escreva um comando", "prima",
  "ficheiro", "ecrã"), "a" and an infinitive for what is going on ("a
  guardar"), and the spelling of the 1990 agreement.
- Names given by the user go in quotation marks: “%1”, and « %1 » in French.
  Their gender is unknown, so no word of the sentence agrees with them.
- What is typed stays in English and as it is typed: `fillet`, `18k-yellow`,
  `replace`.
- Numbers keep the decimal point, in the texts' examples too.
- In a menu, no two entries take the same letter after `&`.
- A button of the ribbon has room for a word or two: the ribbon, the bars and
  the docks fit a window 1280 pixels wide in every language, which the
  `language_fit` suite checks.

## Layers

The names of the layers Lilivy makes by itself. A design keeps them, so
**one that has been released is never changed** (ADR031).

| English | Spanish | French | Portuguese (Brazil) | Portuguese (Portugal) |
|---|---|---|---|---|
| Default | Predeterminada | Par défaut | Padrão | Predefinida |
| Gems | Gemas | Gemmes | Gemas | Gemas |
| Cutters | Cortadores | Outils de coupe | Cortadores | Cortadores |
| Settings | Engastes | Sertissures | Engastes | Engastes |

## Jewelry

| English | Spanish | French | Portuguese (Brazil) | Portuguese (Portugal) | Note |
|---|---|---|---|---|---|
| alloy | aleación | alliage | liga | liga | |
| bead (pavé) | grano | grain | grão | grão | |
| carat (weight) | quilate, ct | carat, ct | quilate, ct | quilate, ct | "18k" of gold is written as in English |
| cast | fundido | après la fonte | fundido | fundido | The weight of the metal once cast |
| crown | corona | couronne | coroa | coroa | |
| culet | culet | colette | culaça | culaça | *Culata* names the pavilion in some countries, and so does the French *culasse* |
| cut (of a gem) | talla | taille | lapidação | lapidação | Spanish: never of a ring's size |
| cutter | cortador | outil de coupe | cortador | cortador | The solid that cuts a seat |
| gem, stone | gema, piedra | gemme, pierre | gema, pedra | gema, pedra | As the English text has it |
| girdle | filetín | rondiste | cintura | cintura | |
| halo | halo | halo | halo | halo | |
| head | cabeza | chaton | cabeça | cabeça | |
| pavé | pavé | pavé | pavé | pavé | |
| pavilion | pabellón | culasse | pavilhão | pavilhão | |
| profile (of a band) | perfil | profil | perfil | perfil | |
| prong | garra | griffe | garra | garra | |
| ring | anillo | bague | anel | anel | |
| ring size | medida | tour de doigt | número | medida | *Talla* and *taille* are a gem's cut |
| seat | asiento | assise | assento | assento | |
| setting | engaste | sertissure | engaste | engaste | |
| to set (a stone) | engastar | sertir | cravar | cravar | |
| shank | brazo | corps de bague | aro | aro | |
| shrinkage allowance | compensación de contracción | compensation du retrait | compensação de contração | compensação da contração | |
| sterling silver | plata de ley | argent sterling | prata de lei | prata de lei | |
| table | tabla | table | mesa | mesa | |
| wire (of a prong) | alambre | fil | fio | fio | |

### Profiles of a band

| English | Spanish | French | Portuguese (Brazil) | Portuguese (Portugal) | Note |
|---|---|---|---|---|---|
| half round | media caña | demi-jonc | meia-cana | meia-cana | |
| comfort fit | confort | confort | anatômico | anatómico | Round inside |
| flat | plano | plat | reto | reto | |
| knife edge | biselado | couteau | fio de faca | fio de faca | |
| court | cóncavo | jonc | oval | oval | Round inside and out, with thin edges |

### Cuts

| English | Spanish | French | Portuguese (Brazil) | Portuguese (Portugal) |
|---|---|---|---|---|
| round | redonda | ronde | redonda | redonda |
| oval | oval | ovale | oval | oval |
| pear | pera | poire | gota | pera |
| marquise | marquesa | marquise | navete | marquise |
| cushion | cojín | coussin | almofada | almofada |
| heart | corazón | cœur | coração | coração |
| emerald | esmeralda | émeraude | esmeralda | esmeralda |
| Asscher | Asscher | Asscher | Asscher | Asscher |
| baguette | baguette | baguette | baguete | baguete |
| princess | princesa | princesse | princesa | princesa |
| round cabochon | cabujón redondo | cabochon rond | cabochão redondo | cabochão redondo |
| oval cabochon | cabujón oval | cabochon ovale | cabochão oval | cabochão oval |

## Modeling

| English | Spanish | French | Portuguese (Brazil) | Portuguese (Portugal) | Note |
|---|---|---|---|---|---|
| backdrop | fondo | fond | fundo | fundo | |
| batch | lote | lot | lote | lote | |
| chamfer | chaflán, achaflanar | chanfrein, chanfreiner | chanfro, chanfrar | chanfro, chanfrar | |
| command line | línea de comandos | ligne de commande | linha de comando | linha de comandos | |
| current layer | capa actual | calque actuel | camada atual | camada atual | |
| deflection | deflexión | déflexion | deflexão | deflexão | |
| design | diseño | modèle | modelo | modelo | |
| dock, panel | panel | panneau | painel | painel | |
| edge | arista | arête | aresta | aresta | |
| extrude | extruir, extrusión | extruder, extrusion | extrudar, extrusão | extrudir, extrusão | |
| face | cara | face | face | face | |
| fillet | redondeo, redondear | congé, arrondir | arredondamento, arredondar | arredondamento, arredondar | |
| gap | separación | écart | espaçamento | espaçamento | |
| grid | rejilla | grille | grade | grelha | |
| grid snap | ajuste a la rejilla | grille magnétique | snap à grade | snap à grelha | |
| gumball | gumball | gumball | gumball | gumball | As other CAD programs leave it |
| intersection | intersección | intersection | interseção | interseção | |
| layer | capa | calque | camada | camada | |
| loft | transición | lissage | loft | loft | |
| mesh | malla | maillage | malha | malha | |
| ortho | orto | ortho | orto | orto | |
| osnap | referencias | accrochage | snap | snap | Of points to objects |
| plain (without metal) | sin metal | sans métal | sem metal | sem metal | |
| polyline | polilínea | polyligne | polilinha | polilinha | |
| Quick Commands | Acceso rápido | Accès rapide | Acesso rápido | Acesso rápido | The title of a narrow dock |
| rail | carril | rail | trilho | carril | |
| render | render, renderizar | rendu | render, renderizar | render, renderizar | |
| revolve | revolución | révolution | revolução | revolução | |
| section | sección | section | seção | secção | |
| solid | sólido | solide | sólido | sólido | |
| surface | superficie | surface | superfície | superfície | |
| sweep | barrido, barrer | balayage, balayer | varredura, varrer | varrimento, varrer | |
| torus | toro | tore | toro | toro | |
| turntable | giro 360° | rotation 360° | giro 360° | rotação 360° | |
| union | unión, unir | union, unir | união, unir | união, unir | |
| view | vista | vue | vista | vista | |
| zoom extents | encuadrar todo | cadrer tout | enquadrar tudo | enquadrar tudo | |
