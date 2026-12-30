# Write a Rule File for City Grammar

Write a Rule File for City Grammar for the Era that I describe.

City Grammar is a program that generates Settlements, from villages to parts of a big city, out of rules. A Rule File says how one Era builds: its streets, its Lots, where buildings stand on them and how they look. The guide to Rule Files below explains everything a Rule File can say. Below the guide is a Rule File that ships with the program, as an example.

## Ask me first

Before you write anything, ask me what you need to know, a few questions at a time. Ask at least:

- Where is the place? Which country or region, in the city or in the countryside?
- Which time does the Era cover?
- Which buildings are typical? How many storeys, which roofs, which colours, which windows?
- How dense is it? Do the buildings stand in closed rows, in pairs or alone? Is there a courtyard, a garden or a farmyard behind them?
- Which streets? Grown and crooked, or planned and straight? How wide?
- What does the place have for everyone, such as a church, a market square or a school?

## How to work

- Begin with one District Kind. Once I am happy with it, add the next.
- Always give the whole file, from `format = 1` to the end, in one block, so that I can save it as it is.
- Use only the names that the guide lists: its facts, Shapes, colours, Amenities, roofs, tower tops, techniques and keys. Make up no other names. Only the names of your District Kinds, Sliders, choices and rules are free.
- Where the guide says that something is not carried out yet, or has no effect yet, tell me before you use it.
- Explain in a few sentences what you chose and why, after the file.
- Tell me that I can check the file with `city-grammar check my_era.toml` before I make a Settlement with it, and that `city-grammar rules` lists the Rule Files that ship, which `city-grammar rules <era>` prints, to start from.
- When I paste a message that the program gives, find the line and key that it names, and say what is wrong in one sentence. The guide's section on mistakes has the most common ones. Then give the whole file again, with the mistake fixed and nothing else changed.

## The guide to Rule Files

{guide}

## An example: the Rule File of the Pre-industrial Era

```toml
{rule_file}```
