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
- Names given by the user go in quotation marks: “%1”. Their gender is
  unknown, so no word of the sentence agrees with them.
- What is typed stays in English and as it is typed: `fillet`, `18k-yellow`,
  `replace`.
- Numbers keep the decimal point, in the texts' examples too.
- In a menu, no two entries take the same letter after `&`.

## Layers

The names of the layers Lilivy makes by itself. A design keeps them, so
**one that has been released is never changed** (ADR031).

| English | Spanish |
|---|---|
| Default | Predeterminada |
| Gems | Gemas |
| Cutters | Cortadores |
| Settings | Engastes |

## Jewelry

| English | Spanish | Note |
|---|---|---|
| alloy | aleación | |
| bead (pavé) | grano | |
| carat (weight) | quilate, ct | "18k" of gold is written as in English |
| cast | fundido | The weight of the metal once cast |
| crown | corona | |
| culet | culet | *Culata* names the pavilion in some countries |
| cut (of a gem) | talla | Never of a ring's size |
| cutter | cortador | The solid that cuts a seat |
| gem, stone | gema, piedra | As the English text has it |
| girdle | filetín | |
| halo | halo | |
| head | cabeza | |
| pavé | pavé | |
| pavilion | pabellón | |
| profile (of a band) | perfil | |
| prong | garra | |
| ring | anillo | |
| ring size | medida | *Talla* is a gem's cut |
| seat | asiento | |
| setting | engaste | |
| shank | brazo | |
| shrinkage allowance | compensación de contracción | |
| sterling silver | plata de ley | |
| table | tabla | |
| wire (of a prong) | alambre | |

### Cuts

| English | Spanish |
|---|---|
| round | redonda |
| oval | oval |
| pear | pera |
| marquise | marquesa |
| cushion | cojín |
| heart | corazón |
| emerald | esmeralda |
| Asscher | Asscher |
| baguette | baguette |
| princess | princesa |
| round cabochon | cabujón redondo |
| oval cabochon | cabujón oval |

## Modeling

| English | Spanish | Note |
|---|---|---|
| backdrop | fondo | |
| batch | lote | |
| chamfer | chaflán, achaflanar | |
| command line | línea de comandos | |
| current layer | capa actual | |
| deflection | deflexión | |
| dock, panel | panel | |
| edge | arista | |
| extrude | extruir, extrusión | |
| face | cara | |
| fillet | redondeo, redondear | |
| gap | separación | |
| grid | rejilla | |
| grid snap | ajuste a la rejilla | |
| gumball | gumball | As other CAD programs leave it |
| intersection | intersección | |
| layer | capa | |
| loft | transición | |
| mesh | malla | |
| ortho | orto | |
| osnap | referencias | Of points to objects |
| plain (without metal) | sin metal | |
| polyline | polilínea | |
| rail | carril | |
| render | render, renderizar | |
| revolve | revolución | |
| section | sección | |
| solid | sólido | |
| surface | superficie | |
| sweep | barrido, barrer | |
| torus | toro | |
| turntable | giro 360° | |
| union | unión, unir | |
| view | vista | |
| zoom extents | encuadrar todo | |
