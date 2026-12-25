CREATE TABLE "images" (
	"id" text PRIMARY KEY NOT NULL,
	"recipe_id" text NOT NULL,
	"key" text NOT NULL,
	"width" integer NOT NULL,
	"height" integer NOT NULL,
	"caption" text,
	"subjects" text[] DEFAULT '{}' NOT NULL,
	"position" integer NOT NULL,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "library_adds" (
	"recipe_id" text NOT NULL,
	"adder_hash" text NOT NULL,
	CONSTRAINT "library_adds_recipe_id_adder_hash_pk" PRIMARY KEY("recipe_id","adder_hash")
);
--> statement-breakpoint
CREATE TABLE "pending_deletions" (
	"key" text PRIMARY KEY NOT NULL,
	"not_before" timestamp with time zone NOT NULL
);
--> statement-breakpoint
CREATE TABLE "quota_usage" (
	"subject_hash" text NOT NULL,
	"day" date NOT NULL,
	"kind" text NOT NULL,
	"count" integer NOT NULL,
	CONSTRAINT "quota_usage_subject_hash_day_kind_pk" PRIMARY KEY("subject_hash","day","kind")
);
--> statement-breakpoint
CREATE TABLE "recipes" (
	"id" text PRIMARY KEY NOT NULL,
	"title" text NOT NULL,
	"description" text,
	"author" text,
	"tags" text[] DEFAULT '{}' NOT NULL,
	"camera" text,
	"system" text NOT NULL,
	"base" text NOT NULL,
	"settings" jsonb NOT NULL,
	"manage_token_hash" text NOT NULL,
	"owner_device_hash" text,
	"rating_count" integer DEFAULT 0 NOT NULL,
	"rating_sum" integer DEFAULT 0 NOT NULL,
	"rating_score" integer DEFAULT 3000 NOT NULL,
	"library_count" integer DEFAULT 0 NOT NULL,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "reports" (
	"id" text PRIMARY KEY NOT NULL,
	"recipe_id" text NOT NULL,
	"review_id" text,
	"reason" text NOT NULL,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "reviews" (
	"id" text PRIMARY KEY NOT NULL,
	"recipe_id" text NOT NULL,
	"reviewer_hash" text NOT NULL,
	"rating" integer NOT NULL,
	"body" text,
	"author" text,
	"created_at" timestamp with time zone NOT NULL,
	"updated_at" timestamp with time zone NOT NULL
);
--> statement-breakpoint
ALTER TABLE "images" ADD CONSTRAINT "images_recipe_id_recipes_id_fk" FOREIGN KEY ("recipe_id") REFERENCES "public"."recipes"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "library_adds" ADD CONSTRAINT "library_adds_recipe_id_recipes_id_fk" FOREIGN KEY ("recipe_id") REFERENCES "public"."recipes"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "reports" ADD CONSTRAINT "reports_recipe_id_recipes_id_fk" FOREIGN KEY ("recipe_id") REFERENCES "public"."recipes"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "reports" ADD CONSTRAINT "reports_review_id_reviews_id_fk" FOREIGN KEY ("review_id") REFERENCES "public"."reviews"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "reviews" ADD CONSTRAINT "reviews_recipe_id_recipes_id_fk" FOREIGN KEY ("recipe_id") REFERENCES "public"."recipes"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
CREATE INDEX "images_recipe_idx" ON "images" USING btree ("recipe_id","position");--> statement-breakpoint
CREATE INDEX "recipes_created_idx" ON "recipes" USING btree ("created_at","id");--> statement-breakpoint
CREATE INDEX "recipes_system_base_idx" ON "recipes" USING btree ("system","base");--> statement-breakpoint
CREATE INDEX "recipes_popular_idx" ON "recipes" USING btree ("library_count","id");--> statement-breakpoint
CREATE INDEX "recipes_top_idx" ON "recipes" USING btree ("rating_score","id");--> statement-breakpoint
CREATE UNIQUE INDEX "reviews_recipe_reviewer_idx" ON "reviews" USING btree ("recipe_id","reviewer_hash");--> statement-breakpoint
CREATE INDEX "reviews_recipe_created_idx" ON "reviews" USING btree ("recipe_id","created_at","id");