import { expect, test } from "vitest";
import { extractionPrompt } from "../shared/extraction-prompt";
import { specDecompositionSchema } from "./decomposition-schema";

const queue = (...dependencies: number[][]) => ({
  tickets: dependencies.map((depends_on, index) => ({
    title: `Ticket ${index + 1}`,
    body: "## What to build",
    depends_on,
  })),
});
const accepts = (value: unknown) =>
  specDecompositionSchema.safeParse(value).success;

test("a ticket may depend on any earlier ones", () => {
  expect(accepts(queue([], [], [1, 2]))).toBe(true);
});

test("a ticket that depends on itself or a later one is refused", () => {
  expect(accepts(queue([1]))).toBe(false);
  expect(accepts(queue([2], []))).toBe(false);
});

test("a ticket that names the same one twice is refused", () => {
  expect(accepts(queue([], [1, 1]))).toBe(false);
});

test("a queue without tickets is refused", () => {
  expect(accepts(queue())).toBe(false);
});

test("the prompt can show the schema", () => {
  expect(extractionPrompt("queue", specDecompositionSchema)).toContain(
    "depends_on"
  );
});
