import { z } from "zod/v4";

// One spec, cut into tickets. agent-implement-spec.yml writes one GitHub issue
// per entry, in this order, and has them built one at a time.
export const specDecompositionSchema = z
  .strictObject({
    tickets: z
      .array(
        z.strictObject({
          title: z
            .string()
            .min(1)
            .max(100)
            .describe("The issue title. Say what the ticket delivers."),
          body: z
            .string()
            .min(1)
            .describe(
              "The ticket, in Markdown, with a `## What to build`, a `## Done when` and a `## Not part of this`. The review checks the pull request against `## Done when`, so each point has to be checkable from the diff and its tests."
            ),
          depends_on: z
            .array(z.number().int().min(1))
            .describe(
              "The places in this list, counted from 1, of the tickets whose code this one needs. Only earlier ones. Empty when it needs none."
            ),
        })
      )
      .min(1)
      .max(12)
      .describe(
        "The tickets, in build order. More than about eight means that the spec should have been two."
      ),
  })
  // A ticket that waits for itself or a later one would never be built, and
  // GitHub refuses the same link twice.
  .superRefine(({ tickets }, context) => {
    tickets.forEach(({ depends_on }, index) => {
      if (new Set(depends_on).size < depends_on.length) {
        context.addIssue({
          code: "custom",
          path: ["tickets", index, "depends_on"],
          message: `Ticket ${index + 1} names the same ticket twice.`,
        });
      }
      for (const place of depends_on) {
        if (place > index) {
          context.addIssue({
            code: "custom",
            path: ["tickets", index, "depends_on"],
            message: `Ticket ${index + 1} depends on ticket ${place}, which is not an earlier one.`,
          });
        }
      }
    });
  })
  .describe("The spec, cut into tickets in build order.");
